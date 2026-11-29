/* CMD_DEEP_SLEEP request parsing and the stored-cycle patch. See od_deep_sleep.h. */
#include "od_deep_sleep.h"

#include <stddef.h>
#include <string.h>

#include "od_config_tlv.h"
#include "opendisplay_structs.h"

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool in_range(uint32_t s)
{
    return s >= OD_DEEP_SLEEP_MIN_SECONDS && s <= OD_DEEP_SLEEP_MAX_SECONDS;
}

uint8_t od_deep_sleep_parse(od_span_t payload, struct od_deep_sleep_req *out)
{
    uint16_t first16;
    uint8_t flags;

    memset(out, 0, sizeof(*out));
    if (payload.p == NULL || payload.n < 2u) {
        return OD_DEEP_SLEEP_PARSE_OK;   /* empty or malformed 1 byte: no override */
    }
    first16 = (uint16_t)(((uint16_t)payload.p[0] << 8) | payload.p[1]);

    if (payload.n < OD_DEEP_SLEEP_EXT_LEN || payload.p[2] != OD_DEEP_SLEEP_EXT_VERSION) {
        /* Short form, or a tail this firmware does not know: exactly what pre-2.7 firmware
         * does with the same bytes. The 60 s floor is a clamp here, as it always was. */
        out->first_s = first16;
        if (out->first_s != 0u && out->first_s < OD_DEEP_SLEEP_MIN_SECONDS) {
            out->first_s = OD_DEEP_SLEEP_MIN_SECONDS;
        }
        return OD_DEEP_SLEEP_PARSE_OK;
    }

    flags = payload.p[3];
    out->extended = true;
    out->persist = (flags & OD_DEEP_SLEEP_FLAG_PERSIST) != 0u;
    out->cycle_s = rd_le32(payload.p + 4);
    out->first_s = rd_le32(payload.p + 8);
    if (out->first_s == 0u) {
        out->first_s = first16;
    }

    if ((flags & OD_DEEP_SLEEP_FLAG_RESERVED) != 0u) {
        return OD_ERR_DEEP_SLEEP_BAD_ARGS;
    }
    if (out->cycle_s != 0u && !in_range(out->cycle_s)) {
        return OD_ERR_DEEP_SLEEP_BAD_ARGS;
    }
    if (out->persist &&
        (out->cycle_s == 0u || out->cycle_s > OD_DEEP_SLEEP_PERSIST_MAX_SECONDS)) {
        return OD_ERR_DEEP_SLEEP_BAD_ARGS;
    }
    if (out->first_s != 0u && !in_range(out->first_s)) {
        return OD_ERR_DEEP_SLEEP_BAD_ARGS;
    }
    return OD_DEEP_SLEEP_PARSE_OK;
}

/* ------------------------------------------------------------------ stored-config patch --- */

#define OD_DS_MAX_POWER_PACKETS 8u

struct patch_ctx {
    const uint8_t *base;
    uint32_t offsets[OD_DS_MAX_POWER_PACKETS];
    unsigned count;
    bool overflow;
};

static bool collect_power(void *vctx, uint8_t packet_id, od_span_t body)
{
    struct patch_ctx *ctx = (struct patch_ctx *)vctx;

    if (packet_id != OD_PKT_POWER || body.n < sizeof(struct PowerOption)) {
        return true;
    }
    if (ctx->count >= OD_DS_MAX_POWER_PACKETS) {
        ctx->overflow = true;
        return true;
    }
    ctx->offsets[ctx->count++] = (uint32_t)(body.p - ctx->base) +
                                 (uint32_t)offsetof(struct PowerOption, deep_sleep_time_seconds);
    return true;
}

unsigned od_deep_sleep_patch_config(uint8_t *blob, uint32_t len, uint16_t seconds)
{
    struct patch_ctx ctx;
    od_span_t span;
    bool crc_was_good;

    if (blob == NULL || len < OD_CFG_TLV_HEADER_LEN + OD_CFG_TLV_CRC_LEN) {
        return 0u;
    }
    memset(&ctx, 0, sizeof(ctx));
    ctx.base = blob;
    span = od_span_make(blob, len);
    if (od_config_tlv_walk(span, collect_power, &ctx, NULL, NULL) != OD_CFG_TLV_OK ||
        ctx.count == 0u || ctx.overflow) {
        return 0u;   /* nothing written: a blob we cannot fully account for is left alone */
    }

    crc_was_good = od_config_tlv_crc16(od_span_take(span, len - OD_CFG_TLV_CRC_LEN)) ==
                   (uint16_t)((uint16_t)blob[len - 2u] | ((uint16_t)blob[len - 1u] << 8));

    for (unsigned i = 0; i < ctx.count; ++i) {
        blob[ctx.offsets[i]]      = (uint8_t)(seconds & 0xFFu);
        blob[ctx.offsets[i] + 1u] = (uint8_t)(seconds >> 8);
    }
    if (crc_was_good) {
        const uint16_t crc = od_config_tlv_crc16(od_span_take(span, len - OD_CFG_TLV_CRC_LEN));
        blob[len - 2u] = (uint8_t)(crc & 0xFFu);
        blob[len - 1u] = (uint8_t)(crc >> 8);
    }
    return ctx.count;
}
