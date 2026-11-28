/* display_native: display 0 on a built-in controller driver, selected by 0xB3 (od_controller_esp).
 *
 * IT8951 (display_it8951.cpp, plain ESP-IDF SPI) is in every build. The MCU-timed parallel panels
 * (display_fastepd.cpp) are only in builds that define OPENDISPLAY_FASTEPD; without it a parallel
 * 0xB3 is not a native panel and the display stays command-driven (displayConfigUsesNativeDriver).
 * Every call here acts on whichever of the two display 0 names. */
#ifndef DISPLAY_NATIVE_H
#define DISPLAY_NATIVE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool native_init_failed(void);
void native_prepare_hardware(void);
void native_epaper_begin(void);
void native_full_update(void);
bool native_wait_refresh(int timeout_sec);
void native_sleep_after_refresh(void);

void native_boot_write_row(uint16_t y, const uint8_t *row, unsigned pitch);
void native_boot_skip_planes(void);

void native_direct_write_reset(void);
/* False when the bytes did not land: init failed, or past the end of the frame. */
bool native_direct_write_chunk(const uint8_t *data, uint32_t len);
/* refresh_mode: 0 = REFRESH_FULL, 1 = REFRESH_FAST. */
void native_direct_refresh(int refresh_mode);
void native_direct_sleep(void);
/* The next push fully re-initialises the controller. Call whenever the panel rail is cut. */
void native_mark_hw_deinitialized(void);

void native_partial_prepare(uint16_t x, uint16_t y, uint16_t w, uint16_t h);
bool native_partial_write_chunk(const uint8_t *data, uint32_t len);
bool native_partial_refresh(int refresh_mode);

#ifdef __cplusplus
}
#endif

#endif /* DISPLAY_NATIVE_H */
