/* od_sleep_hold_entry over SystemConfig: unused markers, the level mask, the bounds. */
#include <assert.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>

#include "od_sleep_hold.h"

int main(void)
{
    struct SystemConfig sc;
    uint8_t pin = 0;
    bool high = false;

    memset(&sc, 0, sizeof sc);
    for (uint8_t i = 0; i < OD_SLEEP_HOLD_MAX; i++) assert(!od_sleep_hold_entry(&sc, i, &pin, &high));

    sc.sleep_hold_pins[0] = 39;
    sc.sleep_hold_pins[1] = 0xFF;
    sc.sleep_hold_pins[2] = 21;
    sc.sleep_hold_pins[7] = 5;
    sc.sleep_hold_high = 0x84;   /* entries 2 and 7 */

    assert(od_sleep_hold_entry(&sc, 0, &pin, &high) && pin == 39 && !high);
    assert(!od_sleep_hold_entry(&sc, 1, &pin, &high));
    assert(od_sleep_hold_entry(&sc, 2, &pin, &high) && pin == 21 && high);
    assert(od_sleep_hold_entry(&sc, 7, &pin, &high) && pin == 5 && high);
    assert(!od_sleep_hold_entry(&sc, 8, &pin, &high));
    assert(!od_sleep_hold_entry(NULL, 0, &pin, &high));

    /* The fields sit where the reserved bytes were: byte 5 onward, pwr_pin_2 still at 20. */
    assert(offsetof(struct SystemConfig, sleep_hold_pins) == 5);
    assert(offsetof(struct SystemConfig, sleep_hold_high) == 13);
    assert(offsetof(struct SystemConfig, pwr_pin_2) == 20);

    printf("sleep_hold: ok\n");
    return 0;
}
