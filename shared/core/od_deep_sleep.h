/* od_deep_sleep -- CMD_DEEP_SLEEP (0x0053) request parsing and the stored-cycle patch.
 *
 * Pure: no HAL, no target state. A target that implements timer deep sleep parses the request
 * here, applies its own policy gates (battery, deep sleep enabled), and on PERSIST patches the
 * stored config record with od_deep_sleep_patch_config() before saving it.
 *
 * Wire shapes (opendisplay_protocol.h, CMD_DEEP_SLEEP):
 *   []                                               no override
 *   [first:2 BE]                                     one-shot override (60 s floor, clamped)
 *   [first:2 BE][ver][flags][cycle:4 LE][first32:4 LE]  extended (ver = 1), refused out of range
 */
#ifndef OD_DEEP_SLEEP_H
#define OD_DEEP_SLEEP_H

#include <stdbool.h>
#include <stdint.h>

#include "opendisplay_protocol.h"
#include "od_span.h"

#ifdef __cplusplus
extern "C" {
#endif

struct od_deep_sleep_req {
    bool     extended;   /* the tail was understood: the caller must ACK before sleeping */
    bool     persist;    /* extended only: write cycle_s into stored config if it differs */
    uint32_t first_s;    /* first sleep; 0 = no override (use the cycle in force) */
    uint32_t cycle_s;    /* extended only: new cycle; 0 = keep the current one */
};

/* Parse a 0x0053 payload (the bytes after the opcode).
 * Returns 0xFF on success, otherwise the OD_ERR_DEEP_SLEEP_* code to NACK with
 * (only OD_ERR_DEEP_SLEEP_BAD_ARGS today). Short forms never fail: a 1-byte payload is
 * no override, and a short-form value under OD_DEEP_SLEEP_MIN_SECONDS is clamped up to it.
 * In the extended form, first_s is resolved: first32, else first, else 0 (one cycle). */
#define OD_DEEP_SLEEP_PARSE_OK 0xFFu
uint8_t od_deep_sleep_parse(od_span_t payload, struct od_deep_sleep_req *out);

/* Write `seconds` into deep_sleep_time_seconds of every power_option (0x04) packet in a config
 * blob (the parse keeps the last one, so every copy is patched). If the blob's trailing CRC-16
 * matched before, it is recomputed; a blob whose advisory CRC was already wrong keeps its
 * stored value, so the patch never makes a bad blob look good.
 * Returns the number of packets patched; 0 = no power packet or a blob that does not walk
 * cleanly (nothing written). */
unsigned od_deep_sleep_patch_config(uint8_t *blob, uint32_t len, uint16_t seconds);

#ifdef __cplusplus
}
#endif

#endif /* OD_DEEP_SLEEP_H */
