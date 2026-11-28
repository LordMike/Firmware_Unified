/* See display_native.h. */
#include "display_native.h"

#include "display_it8951.h"
#include "display_service.h"
#include "od_controller_esp.h"
#include "od_sensor_sht40.h"
#include "structs.h"
#if defined(OPENDISPLAY_FASTEPD)
#include "display_fastepd.h"
#endif

extern struct od_config globalConfig;

/* E1003 wiring, kept for any pin the config leaves unset. */
static int8_t s_mosi = 9;
static int8_t s_miso = 8;
static int8_t s_sclk = 7;
static int8_t s_cs = 10;
static int8_t s_rst = 12;
static int8_t s_busy = 13;
static int8_t s_en = 11;
static int8_t s_ite_en = 21;

static bool is_it8951(void) {
    return globalConfig.display_count > 0 && od_controller_esp()->cls == OD_CTRL_CLASS_IT8951;
}

/* SCLK/MOSI/CS/BUSY/RST from the DisplayConfig; MISO, EN and ITE_EN from 0xB3. */
static void it8951_load_pins(const struct DisplayConfig &d) {
    const struct od_controller_desc *c = od_controller_esp();
    if (d.clk_pin != 0xFF) s_sclk = (int8_t)d.clk_pin;
    if (d.data_pin != 0xFF) s_mosi = (int8_t)d.data_pin;
    if (d.cs_pin != 0xFF) s_cs = (int8_t)d.cs_pin;
    if (d.reset_pin != 0xFF) s_rst = (int8_t)d.reset_pin;
    if (d.busy_pin != 0xFF) s_busy = (int8_t)d.busy_pin;
    if (c->miso_pin != OD_CTRL_PIN_NONE) s_miso = (int8_t)c->miso_pin;
    s_en = c->en_pin != OD_CTRL_PIN_NONE ? (int8_t)c->en_pin : -1;
    s_ite_en = c->ite_en_pin != OD_CTRL_PIN_NONE ? (int8_t)c->ite_en_pin : -1;
}

/* 4 bpp when 0xB3 says GRAY16 or the scheme is GRAY16; 1 bpp otherwise. */
static bool it8951_gray16(const struct DisplayConfig &d) {
    return (od_controller_esp()->flags & OD_CTRL_FLAG_GRAY16) != 0u ||
           d.color_scheme == OD_COLOR_SCHEME_GRAY16;
}

/* Pins, mounting, VCOM and geometry, from the config each time: a CONFIG_WRITE can change any. */
static void it8951_load(void) {
    const struct DisplayConfig &d = globalConfig.displays[0];
    const struct od_controller_desc *c = od_controller_esp();
    it8951_load_pins(d);
    od_it8951_set_layout((c->flags & OD_CTRL_FLAG_MIRRORED) != 0u, c->vcom_mv);
    od_it8951_set_panel(s_mosi, s_miso, s_sclk, s_cs, s_busy, s_rst, s_en, s_ite_en,
                        d.pixel_width, d.pixel_height, it8951_gray16(d));
}

static void it8951_update_temperature(void) {
    const struct od_controller_desc *c = od_controller_esp();
    int temp_c = 0;
    bool valid = (c->flags & OD_CTRL_FLAG_TEMP_SENSOR) != 0u &&
                 od_sensor_sht40_read_temp_c(&globalConfig, &temp_c);

    if (!valid && c->default_temp_c != OD_CTRL_TEMP_DEFAULT) {
        temp_c = c->default_temp_c;
        valid = true;
    }
    od_it8951_set_temperature(valid, temp_c);
}

/* The parallel branch of each call: FastEPD where the build has it, nothing otherwise (no
 * parallel panel reaches here then, see display_native.h). */
#if defined(OPENDISPLAY_FASTEPD)
#define PARALLEL(call) call
#define PARALLEL_OR(call, otherwise) call
#else
#define PARALLEL(call) ((void)0)
#define PARALLEL_OR(call, otherwise) (otherwise)
#endif

extern "C" {

bool native_init_failed(void) {
    return is_it8951() ? od_it8951_init_failed() : PARALLEL_OR(fastepd_init_failed(), true);
}

void native_prepare_hardware(void) {
    if (is_it8951()) { it8951_load(); od_it8951_prepare_hardware(); return; }
}

void native_epaper_begin(void) {
    if (is_it8951()) { it8951_load(); od_it8951_epaper_begin(); return; }
    PARALLEL(fastepd_epaper_begin());
}

void native_full_update(void) {
    if (is_it8951()) { it8951_update_temperature(); od_it8951_full_update(); return; }
    PARALLEL(fastepd_full_update());
}

bool native_wait_refresh(int timeout_sec) {
    if (is_it8951()) return od_it8951_wait_refresh(timeout_sec);
    return PARALLEL_OR(fastepd_wait_refresh(timeout_sec), false);
}

void native_sleep_after_refresh(void) {
    if (is_it8951()) { od_it8951_sleep_after_refresh(); return; }
    PARALLEL(fastepd_sleep_after_refresh());
}

void native_boot_write_row(uint16_t y, const uint8_t *row, unsigned pitch) {
    if (is_it8951()) { od_it8951_boot_write_row(y, row, pitch); return; }
    PARALLEL(fastepd_boot_write_row(y, row, pitch));
}

void native_boot_skip_planes(void) {
    if (is_it8951()) { od_it8951_boot_skip_planes(); return; }
}

void native_direct_write_reset(void) {
    if (is_it8951()) { od_it8951_direct_write_reset(); return; }
    PARALLEL(fastepd_direct_write_reset());
}

bool native_direct_write_chunk(const uint8_t *data, uint32_t len) {
    if (is_it8951()) return od_it8951_direct_write_chunk(data, len);
    return PARALLEL_OR(fastepd_direct_write_chunk(data, len), false);
}

void native_direct_refresh(int refresh_mode) {
    if (is_it8951()) {
        it8951_update_temperature();
        od_it8951_direct_refresh(refresh_mode);
        return;
    }
    PARALLEL(fastepd_direct_refresh(refresh_mode));
}

void native_direct_sleep(void) {
    if (is_it8951()) { od_it8951_direct_sleep(); return; }
    PARALLEL(fastepd_direct_sleep());
}

void native_mark_hw_deinitialized(void) {
    if (is_it8951()) { od_it8951_mark_hw_deinitialized(); return; }
    PARALLEL(fastepd_mark_hw_deinitialized());
}

void native_partial_prepare(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    if (is_it8951()) { od_it8951_partial_prepare(x, y, w, h); return; }
    PARALLEL(fastepd_partial_prepare(x, y, w, h));
}

bool native_partial_write_chunk(const uint8_t *data, uint32_t len) {
    if (is_it8951()) return od_it8951_partial_write_chunk(data, len);
    return PARALLEL_OR(fastepd_partial_write_chunk(data, len), false);
}

bool native_partial_refresh(int refresh_mode) {
    if (is_it8951()) {
        it8951_update_temperature();
        return od_it8951_partial_refresh(refresh_mode);
    }
    return PARALLEL_OR(fastepd_partial_refresh(refresh_mode), false);
}

} // extern "C"

/* The panel SPI bus release before deep sleep (display_service.h). The IT8951 owns its own
 * spi_master device; the parallel driver never takes SPI; the FastEPD adapter's SPI object is
 * released by display_fastepd.cpp, which owns it. SPI panels on od_display release their bus in
 * od_epd_esp_close(). */
void displayReleaseSpiBus(void) {
    if (is_it8951()) {
        od_it8951_release_bus();
        return;
    }
    PARALLEL(fastepd_release_spi_bus());
}
