/* esp32_it8951_test -- targets/esp32-idf/src/display_it8951.cpp on host fakes (fake_esp32/).
 *
 * The driver keeps one DMA row buffer and no framebuffer: every frame, 1-bit or 16-gray, streams
 * into the controller row by row. These cases check:
 * - that the depth is chosen per stream, so one config serves 1-bit and 16-gray frames;
 * - that a short stream still loads a whole frame, padded white, and an overrun is refused;
 * - that the refresh sends the waveform it is given;
 * - that a geometry change never writes past an allocation (the fake heap keeps guard bytes);
 * - that a refresh timeout is reported and powers the controller down;
 * - that a failed init switches the board supply (EN) and controller supply (ITE_EN) off. */
#include "display_it8951.h"
#include "fake_esp32.h"

#include <stdio.h>
#include <string.h>

static unsigned g_checks;
static unsigned g_failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                        \
    } while (0)

enum { MOSI = 9, MISO = 8, SCLK = 7, CS = 10, BUSY = 13, RST = 12, EN = 11, ITE_EN = 21 };

static uint8_t g_data[8192];

static void panel(uint16_t w, uint16_t h, bool gray16, bool mirrored = true)
{
    od_it8951_set_layout(mirrored, 0u);
    od_it8951_set_panel(MOSI, MISO, SCLK, CS, BUSY, RST, EN, ITE_EN, w, h, gray16);
}

/* Init answers DEV_INFO with a plausible panel; afterwards every register reads 0 (LUT idle). */
static void begin(void)
{
    fake_esp32_rx_word = 0x0400u;
    od_it8951_epaper_begin();
    fake_esp32_rx_word = 0u;
}

static void power_cycle(void)
{
    od_it8951_sleep();
    od_it8951_mark_hw_deinitialized();
}

/* One config, both depths: a 1-bit frame then a 16-gray frame, each loaded whole. */
static void test_depth_per_stream(void)
{
    fake_esp32_reset();
    panel(64u, 8u, false);
    begin();
    CHECK(!od_it8951_init_failed());

    fake_esp32_log_clear();
    CHECK(od_it8951_stream_begin(false));          /* 8 B rows */
    memset(g_data, 0x00, 64u);
    CHECK(od_it8951_stream_write(g_data, 64u));
    od_it8951_refresh(OD_IT8951_WAVE_A2);
    CHECK(fake_esp32_bulk_bytes == 64u);
    CHECK(fake_esp32_last_dpy_mode() == (int)OD_IT8951_WAVE_A2);
    power_cycle();

    begin();                                       /* the controller is re-initialised */
    fake_esp32_log_clear();
    CHECK(od_it8951_stream_begin(true));           /* 32 B rows, same panel */
    memset(g_data, 0x0F, 256u);
    CHECK(od_it8951_stream_write(g_data, 256u));
    od_it8951_refresh(OD_IT8951_WAVE_GL16);
    CHECK(fake_esp32_bulk_bytes == 256u);
    CHECK(fake_esp32_last_dpy_mode() == (int)OD_IT8951_WAVE_GL16);
    CHECK(fake_esp32_guards_intact());
    power_cycle();
}

/* Rows the host did not send load white; a byte past the frame is refused. */
static void test_short_and_overrun(void)
{
    fake_esp32_reset();
    panel(64u, 8u, false, false);                  /* unmirrored: bytes keep their places */
    begin();

    fake_esp32_log_clear();
    CHECK(od_it8951_stream_begin(false));
    memset(g_data, 0x00, 65u);
    CHECK(od_it8951_stream_write(g_data, 12u));    /* one row and a half */
    od_it8951_refresh(OD_IT8951_WAVE_DU);
    CHECK(fake_esp32_bulk_bytes == 64u);
    CHECK(fake_esp32_bulk_first[0] == 0x00u && fake_esp32_bulk_first[11] == 0x00u);
    CHECK(fake_esp32_bulk_first[12] == 0xFFu && fake_esp32_bulk_first[63] == 0xFFu);

    CHECK(od_it8951_stream_begin(false));
    CHECK(od_it8951_stream_write(g_data, 64u));
    CHECK(!od_it8951_stream_write(g_data, 1u));
    CHECK(fake_esp32_guards_intact());
    power_cycle();
}

/* A mirrored 1-bit row is byte-reversed; an unmirrored one is bit-reversed per byte. */
static void test_mono_row_order(void)
{
    static const uint8_t row[8] = { 0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x80u };

    fake_esp32_reset();
    panel(64u, 1u, false, true);
    begin();
    fake_esp32_log_clear();
    CHECK(od_it8951_stream_begin(false));
    CHECK(od_it8951_stream_write(row, sizeof row));
    od_it8951_refresh(OD_IT8951_WAVE_DU);
    CHECK(fake_esp32_bulk_first[0] == 0x80u && fake_esp32_bulk_first[7] == 0x01u);
    power_cycle();

    panel(64u, 1u, false, false);
    begin();
    fake_esp32_log_clear();
    CHECK(od_it8951_stream_begin(false));
    CHECK(od_it8951_stream_write(row, sizeof row));
    od_it8951_refresh(OD_IT8951_WAVE_DU);
    CHECK(fake_esp32_bulk_first[0] == 0x80u && fake_esp32_bulk_first[7] == 0x01u);
    CHECK(fake_esp32_bulk_first[1] == 0x40u);
    power_cycle();
}

/* 1-bit needs a width that is a multiple of 8; 16-gray does not. */
static void test_accepts(void)
{
    fake_esp32_reset();
    panel(540u, 960u, false);
    CHECK(!od_it8951_accepts(false, OD_IT8951_WAVE_DU));
    CHECK(od_it8951_accepts(true, OD_IT8951_WAVE_GC16));
    CHECK(!od_it8951_accepts(true, OD_IT8951_WAVE_MAX + 1u));
    begin();
    CHECK(!od_it8951_stream_begin(false));
    CHECK(od_it8951_stream_begin(true));
    power_cycle();
}

/* A config write grows the panel between transfers: the row buffer grows with it. */
static void test_growth(void)
{
    fake_esp32_reset();
    panel(800u, 600u, false);
    begin();
    CHECK(!od_it8951_init_failed());

    panel(1872u, 1404u, false);
    CHECK(od_it8951_stream_begin(true));
    memset(g_data, 0x5A, sizeof g_data);
    CHECK(od_it8951_stream_write(g_data, sizeof g_data));
    CHECK(fake_esp32_guards_intact());
    od_it8951_refresh(OD_IT8951_WAVE_GC16);
    CHECK(fake_esp32_guards_intact());
    power_cycle();
}

/* Boot rows at the set_panel depth, top to bottom; a row out of order is dropped. */
static void test_boot_rows(void)
{
    static uint8_t row[936];

    fake_esp32_reset();
    panel(1872u, 1404u, false);
    begin();
    memset(row, 0x00, sizeof row);
    fake_esp32_log_clear();
    for (uint16_t y = 0; y < 1404u; y++) {
        od_it8951_boot_write_row(y, row, 234u);
    }
    od_it8951_boot_write_row(5u, row, 234u);
    od_it8951_full_update();
    CHECK(fake_esp32_bulk_bytes == 234u * 1404u);
    CHECK(fake_esp32_last_dpy_mode() == (int)OD_IT8951_WAVE_GC16);
    CHECK(fake_esp32_guards_intact());
    power_cycle();
}

/* A refresh whose LUT never goes idle reports failed and powers the controller down; the next
 * frame re-initialises it and succeeds. */
static void test_refresh_timeout(void)
{
    fake_esp32_reset();
    panel(64u, 8u, false);
    begin();
    CHECK(od_it8951_stream_begin(false));
    memset(g_data, 0x00, 64u);
    CHECK(od_it8951_stream_write(g_data, 64u));
    fake_esp32_rx_word = 0x0001u;                  /* LUTAFSR stays busy */
    od_it8951_refresh(OD_IT8951_WAVE_DU);
    CHECK(!od_it8951_wait_refresh(30));
    CHECK(fake_esp32_pin_level(EN) == 0);
    CHECK(fake_esp32_pin_level(ITE_EN) == 0);

    begin();
    CHECK(od_it8951_stream_begin(false));
    CHECK(od_it8951_stream_write(g_data, 64u));
    od_it8951_refresh(OD_IT8951_WAVE_DU);
    CHECK(od_it8951_wait_refresh(30));
    power_cycle();
}

static void test_failed_init_powers_down(void)
{
    fake_esp32_reset();
    panel(1872u, 1404u, false);
    fake_esp32_rx_word = 0u;             /* DEV_INFO reads 0: no controller answering */
    od_it8951_epaper_begin();
    CHECK(od_it8951_init_failed());
    CHECK(fake_esp32_pin_level(EN) == 0);
    CHECK(fake_esp32_pin_level(ITE_EN) == 0);
    CHECK(fake_esp32_pin_level(CS) == 1);

    /* A transfer on the failed controller: the bytes are refused, not swallowed. */
    CHECK(!od_it8951_stream_begin(false));
    memset(g_data, 0x5A, 64u);
    CHECK(!od_it8951_stream_write(g_data, 64u));
    od_it8951_mark_hw_deinitialized();
}

int main(void)
{
    test_depth_per_stream();
    test_short_and_overrun();
    test_mono_row_order();
    test_accepts();
    test_growth();
    test_boot_rows();
    test_refresh_timeout();
    test_failed_init_powers_down();
    printf("esp32_it8951: %u checks, %u failures\n", g_checks, g_failures);
    return g_failures == 0u ? 0 : 1;
}
