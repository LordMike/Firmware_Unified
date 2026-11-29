/* deep_sleep_test.c -- host tests for CMD_DEEP_SLEEP parsing and the stored-cycle patch. */
#include "od_deep_sleep.h"
#include "od_config_tlv.h"
#include "opendisplay_structs.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static unsigned g_checks, g_failures;
static const char *g_case = "(none)";
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %s:%d [%s] %s\n", __FILE__, __LINE__, g_case, #c); } } while (0)
#define CASE(n) (g_case = (n))

static uint8_t parse(const uint8_t *p, size_t n, struct od_deep_sleep_req *r)
{
    return od_deep_sleep_parse(od_span_make(p, n), r);
}

static size_t ext(uint8_t *b, uint16_t first16, uint8_t ver, uint8_t flags, uint32_t cycle,
                  uint32_t first32)
{
    b[0] = (uint8_t)(first16 >> 8); b[1] = (uint8_t)first16;
    b[2] = ver; b[3] = flags;
    for (int i = 0; i < 4; ++i) b[4 + i] = (uint8_t)(cycle >> (8 * i));
    for (int i = 0; i < 4; ++i) b[8 + i] = (uint8_t)(first32 >> (8 * i));
    return 12u;
}

static void test_short_forms(void)
{
    struct od_deep_sleep_req r;
    uint8_t b[16];

    CASE("empty");
    CHECK(parse(NULL, 0, &r) == OD_DEEP_SLEEP_PARSE_OK && !r.extended && r.first_s == 0u);
    CASE("one byte is no override");
    b[0] = 0x05;
    CHECK(parse(b, 1, &r) == OD_DEEP_SLEEP_PARSE_OK && r.first_s == 0u);
    CASE("BE seconds");
    b[0] = 0x0E; b[1] = 0x10;   /* 3600 */
    CHECK(parse(b, 2, &r) == OD_DEEP_SLEEP_PARSE_OK && r.first_s == 3600u && !r.extended);
    CASE("short form clamps to the 60 s floor");
    b[0] = 0; b[1] = 5;
    CHECK(parse(b, 2, &r) == OD_DEEP_SLEEP_PARSE_OK && r.first_s == 60u);
    CASE("unknown tail version is the short form");
    ext(b, 600, 0x02, 0x01, 3600, 0);
    CHECK(parse(b, 12, &r) == OD_DEEP_SLEEP_PARSE_OK && !r.extended && r.first_s == 600u);
    CASE("tail shorter than the extended length is ignored");
    ext(b, 600, 0x01, 0x01, 3600, 0);
    CHECK(parse(b, 11, &r) == OD_DEEP_SLEEP_PARSE_OK && !r.extended && r.first_s == 600u);
}

static void test_extended(void)
{
    struct od_deep_sleep_req r;
    uint8_t b[16];

    CASE("first32 wins over first16");
    ext(b, 65535, 1, 0, 3600, 100000);
    CHECK(parse(b, 12, &r) == OD_DEEP_SLEEP_PARSE_OK && r.extended && !r.persist &&
          r.first_s == 100000u && r.cycle_s == 3600u);
    CASE("first32 0 falls back to first16");
    ext(b, 900, 1, 1, 1800, 0);
    CHECK(parse(b, 12, &r) == OD_DEEP_SLEEP_PARSE_OK && r.persist && r.first_s == 900u);
    CASE("both firsts 0 = one cycle");
    ext(b, 0, 1, 0, 1800, 0);
    CHECK(parse(b, 12, &r) == OD_DEEP_SLEEP_PARSE_OK && r.first_s == 0u && r.cycle_s == 1800u);
    CASE("trailing bytes beyond the tail are ignored");
    ext(b, 900, 1, 0, 1800, 0); b[12] = 0xAA;
    CHECK(parse(b, 13, &r) == OD_DEEP_SLEEP_PARSE_OK && r.extended);

    CASE("reserved flag refused");
    ext(b, 900, 1, 0x02, 1800, 0);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
    CASE("cycle below floor refused, not clamped");
    ext(b, 900, 1, 0, 59, 0);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
    CASE("cycle above 7 days refused");
    ext(b, 900, 1, 0, OD_DEEP_SLEEP_MAX_SECONDS + 1u, 0);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
    CASE("7 days accepted in RTC");
    ext(b, 900, 1, 0, OD_DEEP_SLEEP_MAX_SECONDS, 0);
    CHECK(parse(b, 12, &r) == OD_DEEP_SLEEP_PARSE_OK);
    CASE("persist over 65535 refused");
    ext(b, 900, 1, 1, 65536, 0);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
    CASE("persist with cycle 0 refused");
    ext(b, 900, 1, 1, 0, 0);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
    CASE("first below floor refused");
    ext(b, 0, 1, 0, 1800, 30);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
    CASE("first16 below floor refused in the extended form");
    ext(b, 30, 1, 0, 1800, 0);
    CHECK(parse(b, 12, &r) == OD_ERR_DEEP_SLEEP_BAD_ARGS);
}

/* ------------------------------------------------------------------------- config patch --- */

static uint8_t g_blob[512];
static uint32_t g_len;

static void blob_begin(void) { memset(g_blob, 0, sizeof g_blob); g_blob[2] = 1; g_len = 3; }
static uint32_t blob_add(uint8_t id, uint8_t fill)
{
    const uint16_t body = od_config_tlv_body_size(id);
    uint32_t at;
    g_blob[g_len++] = 0; g_blob[g_len++] = id;
    at = g_len;
    memset(&g_blob[g_len], fill, body);
    g_len += body;
    return at;
}
static void blob_end(bool good_crc)
{
    uint16_t crc = od_config_tlv_crc16(od_span_make(g_blob, g_len));
    if (!good_crc) crc ^= 0x5A5Au;
    g_blob[g_len++] = (uint8_t)crc; g_blob[g_len++] = (uint8_t)(crc >> 8);
}
static uint16_t field(uint32_t body_at)
{
    const uint32_t o = body_at + (uint32_t)offsetof(struct PowerOption, deep_sleep_time_seconds);
    return (uint16_t)(g_blob[o] | (g_blob[o + 1] << 8));
}
static bool crc_ok(void)
{
    return od_config_tlv_crc16(od_span_make(g_blob, g_len - 2u)) ==
           (uint16_t)(g_blob[g_len - 2] | (g_blob[g_len - 1] << 8));
}

static void test_patch(void)
{
    uint32_t a, b, sys;
    uint8_t before[512];

    CASE("patch single power packet, CRC recomputed");
    blob_begin(); sys = blob_add(OD_PKT_SYSTEM, 0x11); a = blob_add(OD_PKT_POWER, 0x00);
    blob_add(OD_PKT_DISPLAY, 0x22); blob_end(true);
    memcpy(before, g_blob, g_len);
    CHECK(od_deep_sleep_patch_config(g_blob, g_len, 3600u) == 1u);
    CHECK(field(a) == 3600u);
    CHECK(crc_ok());
    CHECK(g_blob[sys] == 0x11);
    {   /* only the two field bytes and the CRC changed */
        unsigned diffs = 0;
        for (uint32_t i = 0; i < g_len - 2u; ++i) diffs += (before[i] != g_blob[i]);
        CHECK(diffs == 2u);
    }

    CASE("every power packet patched (the parse keeps the last)");
    blob_begin(); a = blob_add(OD_PKT_POWER, 0x00); b = blob_add(OD_PKT_POWER, 0x00); blob_end(true);
    CHECK(od_deep_sleep_patch_config(g_blob, g_len, 900u) == 2u);
    CHECK(field(a) == 900u && field(b) == 900u && crc_ok());

    CASE("bad advisory CRC stays bad");
    blob_begin(); a = blob_add(OD_PKT_POWER, 0x00); blob_end(false);
    CHECK(od_deep_sleep_patch_config(g_blob, g_len, 900u) == 1u);
    CHECK(field(a) == 900u && !crc_ok());

    CASE("no power packet: nothing written");
    blob_begin(); blob_add(OD_PKT_SYSTEM, 0x11); blob_end(true);
    memcpy(before, g_blob, g_len);
    CHECK(od_deep_sleep_patch_config(g_blob, g_len, 900u) == 0u);
    CHECK(memcmp(before, g_blob, g_len) == 0);

    CASE("truncated blob: nothing written");
    blob_begin(); blob_add(OD_PKT_POWER, 0x00); blob_end(true);
    memcpy(before, g_blob, g_len);
    CHECK(od_deep_sleep_patch_config(g_blob, 20u, 900u) == 0u);
    CHECK(memcmp(before, g_blob, g_len) == 0);

    CASE("too short / NULL");
    CHECK(od_deep_sleep_patch_config(NULL, 100u, 1u) == 0u);
    CHECK(od_deep_sleep_patch_config(g_blob, 4u, 1u) == 0u);
}

int main(void)
{
    test_short_forms();
    test_extended();
    test_patch();
    printf("deep_sleep: %u checks, %u failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
