/* Low-battery decision: is this battery too low to keep refreshing the panel?
 *
 * Pure logic over one sample at a time. The target reads the battery, keeps the state (in memory
 * that survives its sleep, if it sleeps) and decides what a low battery makes it do.
 *
 * "Low" is the point a host shows as 5 % and "recovered" is 10 %. A fuel gauge's own percentage
 * is used when it has one. Otherwise the voltage is compared against the same per-chemistry
 * curves py-opendisplay uses for the percentage it shows (opendisplay/battery.py), so the device
 * and its host agree on what "low" means. The chemistry is PowerOption.capacity_estimator, which
 * the battery (power) preset of the simple config sets.
 */

#ifndef OD_BATT_LOW_H
#define OD_BATT_LOW_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Consecutive low samples before the state trips. Recovery is immediate: the recover threshold
 * already sits above the trip one. */
#define OD_BATT_LOW_STRIKES 3u

/* A voltage below this is a sense fault (a wrong or floating pin, a divider that is off), not an
 * empty cell: no chemistry here is still running at 1.5 V. It is treated as no reading. */
#define OD_BATT_LOW_FLOOR_MV 1500

#define OD_BATT_LOW_SOC_TRIP    5u
#define OD_BATT_LOW_SOC_RECOVER 10u

/* Owned by the target; zero is the initial state. */
struct od_batt_low_state {
    uint8_t low;       /* 1 while tripped */
    uint8_t strikes;   /* consecutive low samples while not tripped */
};

struct od_batt_low_input {
    uint8_t power_mode;          /* PowerOption.power_mode; only OD_POWER_MODE_BATTERY is judged */
    uint8_t capacity_estimator;  /* PowerOption.capacity_estimator */
    int32_t voltage_mv;          /* pack voltage, < 0 = no reading */
    uint8_t soc;                 /* fuel-gauge percentage 0..100, 0xFF = no gauge reading */
    int8_t  charging;            /* 1 charging, 0 not, -1 unknown */
};

/* Trip and recover voltages for a chemistry. False for an estimator that has no curve (0 =
 * unset, or a value this firmware does not know); such a battery is never judged low. */
bool od_batt_low_thresholds(uint8_t capacity_estimator, uint16_t *trip_mv, uint16_t *recover_mv);

/* Feed one sample. Returns true while the battery is low.
 *
 * - Not on battery, or no curve for the chemistry: clears the state, false.
 * - Charging clears the state, except for a lithium primary cell, which cannot be charging.
 * - No usable reading leaves a tripped state tripped and an untripped one untripped, and resets
 *   the strike count: a sense fault never trips.
 * - A gauge percentage at or below 5 % is a low sample, unless the voltage is already at the
 *   recover level (a gauge that has not learned the pack yet). Recovery is 10 % or the recover
 *   voltage.
 * - A lithium primary cell, once tripped, stays tripped: it recovers voltage at rest without
 *   gaining charge. Only a new battery (a power-on reset, which zeroes the state) clears it. */
bool od_batt_low_update(struct od_batt_low_state *s, const struct od_batt_low_input *in);

#ifdef __cplusplus
}
#endif

#endif /* OD_BATT_LOW_H */
