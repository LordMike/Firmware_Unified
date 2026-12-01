/* Low-battery decision. See od_batt_low.h. */

#include "od_batt_low.h"

#include "opendisplay_structs.h"

#include <stddef.h>

/* py-opendisplay battery.py at 5 % (trip) and 10 % (recover), interpolated the same way. */
static const struct {
    uint8_t  estimator;
    uint16_t trip_mv;
    uint16_t recover_mv;
} k_thresholds[] = {
    { OD_CAPACITY_EST_LI_ION,          3350u, 3430u },
    { OD_CAPACITY_EST_LIFEPO4,         2750u, 3000u },
    { OD_CAPACITY_EST_SUPERCAP,        3075u, 3150u },
    { OD_CAPACITY_EST_LITHIUM_PRIMARY, 2620u, 2640u },
    { OD_CAPACITY_EST_SEEED_LI_ION,    3300u, 3410u },
};

bool od_batt_low_thresholds(uint8_t capacity_estimator, uint16_t *trip_mv, uint16_t *recover_mv)
{
    for (size_t i = 0; i < sizeof k_thresholds / sizeof k_thresholds[0]; i++) {
        if (k_thresholds[i].estimator == capacity_estimator) {
            if (trip_mv != NULL) {
                *trip_mv = k_thresholds[i].trip_mv;
            }
            if (recover_mv != NULL) {
                *recover_mv = k_thresholds[i].recover_mv;
            }
            return true;
        }
    }
    return false;
}

static void clear(struct od_batt_low_state *s)
{
    s->low = 0u;
    s->strikes = 0u;
}

bool od_batt_low_update(struct od_batt_low_state *s, const struct od_batt_low_input *in)
{
    uint16_t trip_mv;
    uint16_t recover_mv;

    if (s == NULL || in == NULL) {
        return false;
    }
    if (in->power_mode != OD_POWER_MODE_BATTERY ||
        !od_batt_low_thresholds(in->capacity_estimator, &trip_mv, &recover_mv)) {
        clear(s);
        return false;
    }
    const bool primary = in->capacity_estimator == OD_CAPACITY_EST_LITHIUM_PRIMARY;
    if (in->charging == 1 && !primary) {
        clear(s);
        return false;
    }
    if (s->low != 0u && primary) {
        return true;
    }

    const bool have_v = in->voltage_mv >= OD_BATT_LOW_FLOOR_MV;
    const bool have_soc = in->soc <= 100u;
    bool sample_low;
    bool recovered;

    if (have_soc) {
        const bool v_at_recover = have_v && in->voltage_mv >= (int32_t)recover_mv;
        sample_low = in->soc <= OD_BATT_LOW_SOC_TRIP && !v_at_recover;
        recovered = in->soc >= OD_BATT_LOW_SOC_RECOVER || v_at_recover;
    } else if (have_v) {
        sample_low = in->voltage_mv <= (int32_t)trip_mv;
        recovered = in->voltage_mv >= (int32_t)recover_mv;
    } else {
        s->strikes = 0u;
        return s->low != 0u;
    }

    if (s->low != 0u) {
        if (recovered) {
            clear(s);
        }
        return s->low != 0u;
    }
    if (!sample_low) {
        s->strikes = 0u;
        return false;
    }
    if (++s->strikes >= OD_BATT_LOW_STRIKES) {
        s->low = 1u;
        s->strikes = 0u;
    }
    return s->low != 0u;
}
