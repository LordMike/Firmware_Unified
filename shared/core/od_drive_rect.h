/* CMD_DRIVE_WRITE_START (0x0085) flag RECT: a drive mode drawn on a rectangle of the panel.
 *
 * Whether a mode may take a rectangle, and whether it draws against the frame the glass shows,
 * is the config's to say (0xAE tail mode_flags), never the firmware's:
 *   AREA  the mode's waveform drives every pixel in the window to its target and nothing
 *         outside it. Valid only where the controller refreshes just the window (the preset
 *         author declares it). No prior on the wire.
 *   FAST  a differential waveform. A sequence mode streams the rectangle's old plane, then its
 *         new plane, and its sequence makes old == new outside the window; a built-in
 *         controller uses its own record of the glass and asks for it when lost
 *         (od_drive_app.h). On a built-in controller FAST also marks a whole-frame write of the
 *         mode as needing that record.
 * A RECT write must claim the displayed etag (ETAG, non-zero, matching): END's new_etag names
 * the composite, which only the host holding the prior can name. It is never substituted:
 * temp_policy SUBSTITUTE refuses instead, and a built-in controller asks rather than falling
 * back to a full refresh.
 *
 * The flag and the tail fields are not yet in opendisplay_protocol.h / opendisplay_structs.h;
 * the fallbacks below give them their reserved values until a sync carries them.
 */
#ifndef OD_DRIVE_RECT_H
#define OD_DRIVE_RECT_H

#include "od_color.h"
#include "od_span.h"
#include "opendisplay_protocol.h"

#include <stdbool.h>
#include <stdint.h>

#ifndef DRIVE_WRITE_FLAG_RECT
#define DRIVE_WRITE_FLAG_RECT 0x10u
#endif

/* [x:2][y:2][w:2][h:2] LE, after old_etag and before uncompressed_size. */
#define OD_DRIVE_RECT_LEN 8u

/* 0xAE tail, ext_version 1: [ext_version][mode_flags][budget_cost][scrub_before][hold_mask]
 * [held_k_code][rect_align]. Fields past the core may be left off. */
#define OD_DRIVE_MODE_EXT_VERSION    1u
#define OD_DRIVE_MODE_EXT_OFF_FLAGS  1u
#define OD_DRIVE_MODE_EXT_OFF_ALIGN  6u
#ifndef OD_DRIVE_MODE_FLAG_AREA
#define OD_DRIVE_MODE_FLAG_AREA 0x02u
#endif
#ifndef OD_DRIVE_MODE_FLAG_FAST
#define OD_DRIVE_MODE_FLAG_FAST 0x04u
#endif
/* rect_align 0 (or absent): x and w multiples of 8, the byte-addressed RAM X of SPI controllers. */
#define OD_DRIVE_RECT_ALIGN_DEFAULT 8u

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t w;
    uint16_t h;
} od_drive_rect_t;

typedef struct {
    uint8_t flags;   /* OD_DRIVE_MODE_FLAG_*; 0 without a v1 tail */
    uint8_t align;   /* rect_align, OD_DRIVE_RECT_ALIGN_DEFAULT when 0 or absent */
} od_drive_mode_ext_t;

/* The flag bits a RECT-capable handler accepts besides its own; RESERVED still refuses the rest. */
#define OD_DRIVE_FLAG_RESERVED_NO_RECT (DRIVE_WRITE_FLAG_RESERVED & (uint8_t)~DRIVE_WRITE_FLAG_RECT)

/* Consumes the rectangle from *tail when flags carry RECT. Returns false on a short body. */
static inline bool od_drive_rect_take(uint8_t flags, od_span_t *tail, od_drive_rect_t *r,
                                      bool *has)
{
    *has = (flags & DRIVE_WRITE_FLAG_RECT) != 0u;
    if (!*has) {
        return true;
    }
    if (tail->p == NULL || tail->n < OD_DRIVE_RECT_LEN) {
        return false;
    }
    r->x = (uint16_t)(tail->p[0] | ((uint16_t)tail->p[1] << 8));
    r->y = (uint16_t)(tail->p[2] | ((uint16_t)tail->p[3] << 8));
    r->w = (uint16_t)(tail->p[4] | ((uint16_t)tail->p[5] << 8));
    r->h = (uint16_t)(tail->p[6] | ((uint16_t)tail->p[7] << 8));
    *tail = od_span_drop(*tail, OD_DRIVE_RECT_LEN);
    return true;
}

/* A tail body (the bytes after 37 + seq_len) as mode flags and alignment. */
static inline od_drive_mode_ext_t od_drive_mode_ext_parse(const uint8_t *t, uint16_t n)
{
    od_drive_mode_ext_t x = { 0u, OD_DRIVE_RECT_ALIGN_DEFAULT };

    if (t != NULL && n > OD_DRIVE_MODE_EXT_OFF_FLAGS && t[0] == OD_DRIVE_MODE_EXT_VERSION) {
        x.flags = t[OD_DRIVE_MODE_EXT_OFF_FLAGS];
        if (n > OD_DRIVE_MODE_EXT_OFF_ALIGN && t[OD_DRIVE_MODE_EXT_OFF_ALIGN] != 0u) {
            x.align = t[OD_DRIVE_MODE_EXT_OFF_ALIGN];
        }
    }
    return x;
}

/* Controller planes of a rectangle's frame, for od_epd_set_window(). */
static inline uint8_t od_drive_rect_planes(const od_color_geometry_t *g)
{
    return g->layout == OD_COLOR_LAYOUT_CONTROLLER_PLANES ? g->part_count : 1u;
}

/* Bounds and alignment of r on a w x h panel, for a frame of `ppb` pixels per byte. */
static inline bool od_drive_rect_fits(const od_drive_rect_t *r, const od_drive_mode_ext_t *x,
                                      uint32_t panel_w, uint32_t panel_h, uint8_t ppb)
{
    return r->w != 0u && r->h != 0u && (uint32_t)r->x + r->w <= panel_w &&
           (uint32_t)r->y + r->h <= panel_h && ppb != 0u && (x->align % ppb) == 0u &&
           (r->x % x->align) == 0u && (r->w % x->align) == 0u;
}

#ifdef __cplusplus
extern "C" {
#endif

struct DisplayConfig;

/* od_drive_rect.c, built where OD_EPD_WITH_WINDOW or OD_DRIVE_NATIVE is set. */

/* The first 0xAE of `instance` with this mode_index, its tail read as mode flags. A mode with no
 * v1 tail has none: it takes no rectangle and, on a built-in controller, needs no prior. The
 * config index must be built. */
od_drive_mode_ext_t od_drive_mode_ext(uint8_t instance, uint8_t mode);
/* The stream of a RECT write: the rectangle at `scheme`, checked against the panel and the mode's
 * alignment, doubled into old + new planes when `old_plane`. Returns 0 or OD_ERR_DRIVE_*. */
uint8_t od_drive_rect_geometry(const struct DisplayConfig *d, uint8_t scheme,
                               const od_drive_rect_t *r, const od_drive_mode_ext_t *x,
                               bool old_plane, od_color_geometry_t *g);

#ifdef __cplusplus
}
#endif

#endif /* OD_DRIVE_RECT_H */
