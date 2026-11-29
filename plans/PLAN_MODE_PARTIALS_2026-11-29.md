# Plan: partial updates as a drive-mode feature (2026-11-29)

Status: reviewed (Fable, 2026-11-29). Steps 1-2 done and verified on the E1003 (checklist § IT8951 native drive modes); 3-5 open (docs/FOLLOWUPS.md § IT8951 native drive modes).

## Goal

A drive mode (`0x0085` + `0xAE`) can take a rectangle, so one config offers 1-bit and 16-gray
partials on the E1003 and partials on mono, BWR and BWY SPI panels. Every partial fact comes from
the config; a panel gains partials by editing `panels.yaml`, nothing else.

## What exists

- `0x0076` / PIPE partial: old + new 1-bpp planes of a rectangle, `x`/`w` multiples of 8. On
  sequence panels it runs the mode named `"partial"` with a fixed two-plane geometry
  (`od_display.c`); on the IT8951 it hard-codes DU/GC16 (`display_it8951.cpp`). Gated on
  `0x20 partial_update_support` and MONO-only `partial_supported` (`od_color.c`).
- `0x0085`: whole frames at the mode's scheme. ETAG claim optional.
- Sequences: `WINDOW` builds window/counter commands from the rectangle (or the whole panel),
  `FILL` writes a constant plane. On every target but Telink (`OD_EPD_WITH_WINDOW=0`).
- Colour panels: a mode's `hold_mask` (0xAE tail) plus the ETAG prior already drives only
  changed pixels, with whole frames on the wire (py `panels/prior.py`).

## The two kinds, and what decides which

Most SPI controllers refresh the **whole panel from RAM** whatever window the RAM writes used;
only some (UC81xx partial-window `0x90/0x91`, IT8951 `DPY_AREA`) refresh just the window. So:

- **FAST** (differential waveform: DU, A2, SSD16xx fast LUTs, IT8951 DU/GL16/DU4). Needs the prior.
  - Sequence panels: the rectangle frame is **old + new** planes (as `0x0076`), and the sequence
    writes them to the controller's two RAMs inside the window, after `FILL` makes old == new
    outside it, so the whole-panel refresh leaves the rest alone. Works on any controller.
  - IT8951: no old plane on the wire; the controller's record is used, rebuilt by the ask
    (`ETAG_MISMATCH` → load-state write → retry).
- **AREA** (the mode's normal waveform, only in the window). No prior on the wire. **Only valid
  where the controller refreshes only the window**: the preset author declares it on modes whose
  sequence (or controller) does that. The fallback when FAST is not possible.

## Config (the only source)

`0xAE` tail (`ext_version` 1, already parsed by py, ignored by firmware past `37 + seq_len`), made
canonical and read by firmware:

- `mode_flags` bit1 `AREA`, bit2 `FAST` (bit0 `EXPERIMENTAL` stays). Neither = no rectangle.
- new optional byte [5] `rect_align`: `x` and `w` multiple of this; 0 = 8. Must also be a multiple
  of the scheme's pixels per byte. Mirrored IT8951 rows need even widths — covered by the value.

Removed in favour of the flags: the IT8951 waveform table `od_it8951_needs_state()`, the native
scheme whitelist's partial assumptions, and (later) the `"partial"`-by-name lookup on `0x0076`.
`temp_policy`'s upper bits are not used: shipped firmware compares it by equality.

## Wire (`0x0085`)

- Flag bit4 `RECT`: `[x:2][y:2][w:2][h:2]` LE after `old_etag`, before `uncompressed_size`.
- `RECT` requires `ETAG` with a non-zero, matching `old_etag` (`ETAG_MISMATCH` otherwise): END's
  `new_etag` names a composite only the host that knows the prior can name.
- No substitution under `RECT`: `temp_policy` SUBSTITUTE refuses `TEMP_RANGE`, and the IT8951
  does not fall back to GC16 — it asks.
- Mode without `AREA`/`FAST` → `UNSUPPORTED`. Bounds/alignment → `BAD_ARGS`. Non-linear frame
  layout (`!od_color_layout_is_linear()`) → `UNSUPPORTED`. `PIPELINED` stays refused.
- Size: `geometry(mode_scheme, w, h).total_bytes × passes`, ×2 (old first) for a FAST sequence mode.
- Every pass uses the same window. Set after mode selection, before `check_pass`/`begin_pass`
  (incl. deferred INLINE_LUT begin).
- BG22 takes `RECT` in its own handler (+1 KB flash, no RAM); a target without `WINDOW` refuses
  it `UNSUPPORTED` explicitly, never by mask.
- Hosts gate on the mode flags plus the capability tail, not on `proto_minor` alone.

Until the canonical protocol (`../OpenDisplay_org/opendisplay-protocol`) carries these, the
firmware defines `DRIVE_WRITE_FLAG_RECT`, the flag bits and `rect_align` locally behind
`#ifndef`, the way `OD_COLOR_SCHEME_GRAY8` is; the vendored headers are not hand-edited.

## Two-plane BWR / BWY / GRAY4

- Framing: `od_color_direct_geometry(scheme, w, h)` gives both planes cropped; `od_epd_next_plane`
  walks to the second `IMAGE`. The sequence must re-issue the RAM counter (`WINDOW`) before each
  RAM write.
- AREA: only on a controller with a real partial window (UC81xx class).
- FAST: a MONO mode, B/W only, old + new on the wire. On SSD16xx-class BWR the old plane lands in
  the colour RAM, so after it the colour RAM no longer holds the colour plane: the **next colour
  update must be a full frame**. The host tracks that; the device enforces it by clearing the
  displayed etag's "colour valid" — open question 2.
- `FILL` writes constants only; "keep" a RAM means not writing it.

## Colour (Spectra 6, BWRY)

Deferred. `hold_mask` already drives only changed pixels; `RECT` adds link-time savings only. Revisit after mono/BWR, on the colour-lab units with Jonas's
go-ahead.

## py

- `show(img, mode=..., region="auto" | (x, y, w, h) | None)`.
- Dither the whole frame at the mode's scheme, diff against the stored last frame, pad to
  `rect_align`, crop, pack (old + new for FAST sequence modes).
- Fallback: FAST if valid at that depth → AREA → full frame. SPI FAST 1-bit after a gray frame
  falls back; the IT8951 does not need to.
- `0x0076` keeps PIPE partials for mono panels; `RECT` has no PIPE path.

## Order

1. Firmware, shared: tail reader, `RECT` parse and checks, window plumbing, BG22 refusal, host
   tests (window survives to pass N, claim required, no substitution, sizes).
2. IT8951 native: rectangle at either depth, FAST/AREA from config, needs-state table removed.
   Presets: E1003 modes gain flags. Verify on the E1003.
3. Protocol PR in `OpenDisplay_org/opendisplay-protocol` (on Jonas's go-ahead), then header sync
   and removal of the local fallbacks.
4. py.
5. One SSD16xx mono and one BWR/BWY unit on glass.

## Open questions

1. Does any BWR/BWY preset's controller have a true partial window (AREA), or is FAST B/W-only the
   only partial they get? The 2.9in BWRY JD controller does: its `0x83` window limits the refresh
   to the window for the stock colour waveform and the `partial_bw` table (checklist § EFR32BG22
   drive-mode rectangles). Other BWR/BWY/BWRY controllers are open.
2. How the device knows the colour RAM is stale after a B/W FAST on BWR — or leave it to the host.
3. Distinct error codes for rectangle bounds/alignment.
