/* od_sleep_hold -- the pins SystemConfig (0x01) asks to hold through deep sleep.
 *
 * sleep_hold_pins[i] is a GPIO, 0 or 0xFF an unused entry (a config written before the field
 * existed has zeros there, and must hold nothing). sleep_hold_high bit i picks HIGH for entry i,
 * LOW otherwise. Pure: the target drives and latches the pads. */
#ifndef OD_SLEEP_HOLD_H
#define OD_SLEEP_HOLD_H

#include <stdbool.h>
#include <stdint.h>

#include "opendisplay_structs.h"

#define OD_SLEEP_HOLD_MAX 8u

/* Entry i of sc: true and *pin / *high set when it names a pin, false when unused. */
static inline bool od_sleep_hold_entry(const struct SystemConfig *sc, uint8_t i, uint8_t *pin,
                                       bool *high)
{
    if (sc == 0 || i >= OD_SLEEP_HOLD_MAX) return false;
    const uint8_t p = sc->sleep_hold_pins[i];
    if (p == 0u || p == 0xFFu) return false;
    *pin = p;
    *high = ((sc->sleep_hold_high >> i) & 1u) != 0u;
    return true;
}

#endif
