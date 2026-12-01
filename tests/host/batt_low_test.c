/* The shared low-battery decision (od_batt_low). */

#include "od_batt_low.h"
#include "opendisplay_structs.h"

#include "od_check.h"

#include <string.h>

static struct od_batt_low_input in_v(uint8_t estimator, int32_t mv)
{
    struct od_batt_low_input in;

    memset(&in, 0, sizeof in);
    in.power_mode = OD_POWER_MODE_BATTERY;
    in.capacity_estimator = estimator;
    in.voltage_mv = mv;
    in.soc = 0xFFu;
    in.charging = -1;
    return in;
}

/* Feeds the same sample n times; returns the last result. */
static bool feed(struct od_batt_low_state *s, const struct od_batt_low_input *in, unsigned n)
{
    bool low = false;

    for (unsigned i = 0; i < n; i++) {
        low = od_batt_low_update(s, in);
    }
    return low;
}

static void test_thresholds(void)
{
    uint16_t trip = 0, rec = 0;

    CASE("thresholds are the host curves at 5 % and 10 %");
    CHECK(od_batt_low_thresholds(OD_CAPACITY_EST_LI_ION, &trip, &rec));
    CHECK(trip == 3350u && rec == 3430u);
    CHECK(od_batt_low_thresholds(OD_CAPACITY_EST_LIFEPO4, &trip, &rec));
    CHECK(trip == 2750u && rec == 3000u);
    CHECK(od_batt_low_thresholds(OD_CAPACITY_EST_SUPERCAP, &trip, &rec));
    CHECK(trip == 3075u && rec == 3150u);
    CHECK(od_batt_low_thresholds(OD_CAPACITY_EST_LITHIUM_PRIMARY, &trip, &rec));
    CHECK(trip == 2620u && rec == 2640u);
    CHECK(od_batt_low_thresholds(OD_CAPACITY_EST_SEEED_LI_ION, &trip, &rec));
    CHECK(trip == 3300u && rec == 3410u);

    CASE("no curve: unset and unknown estimators");
    CHECK(!od_batt_low_thresholds(0u, &trip, &rec));
    CHECK(!od_batt_low_thresholds(6u, NULL, NULL));
    CHECK(!od_batt_low_thresholds(0xFFu, NULL, NULL));
}

static void test_voltage_trip_and_recover(void)
{
    struct od_batt_low_state s = {0, 0};
    struct od_batt_low_input in = in_v(OD_CAPACITY_EST_LI_ION, 3300);

    CASE("three low samples trip, two do not");
    CHECK(!feed(&s, &in, 2u));
    CHECK(s.strikes == 2u);
    CHECK(od_batt_low_update(&s, &in));
    CHECK(s.low == 1u && s.strikes == 0u);

    CASE("the trip voltage itself is low");
    {
        struct od_batt_low_state t = {0, 0};
        struct od_batt_low_input at = in_v(OD_CAPACITY_EST_LI_ION, 3350);
        CHECK(feed(&t, &at, 3u));
        at.voltage_mv = 3351;
        t.low = 0u;
        CHECK(!feed(&t, &at, 5u));
    }

    CASE("a good sample between low ones resets the count");
    {
        struct od_batt_low_state t = {0, 0};
        struct od_batt_low_input good = in_v(OD_CAPACITY_EST_LI_ION, 3700);
        CHECK(!feed(&t, &in, 2u));
        CHECK(!od_batt_low_update(&t, &good));
        CHECK(t.strikes == 0u);
        CHECK(!feed(&t, &in, 2u));
    }

    CASE("between trip and recover it stays tripped");
    in.voltage_mv = 3400;
    CHECK(od_batt_low_update(&s, &in));
    CASE("at the recover voltage it clears at once");
    in.voltage_mv = 3430;
    CHECK(!od_batt_low_update(&s, &in));
    CHECK(s.low == 0u);
}

static void test_no_reading_never_trips(void)
{
    struct od_batt_low_state s = {0, 0};

    CASE("no reading, and a reading below the floor, are not low");
    {
        struct od_batt_low_input none = in_v(OD_CAPACITY_EST_LI_ION, -1);
        struct od_batt_low_input zero = in_v(OD_CAPACITY_EST_LI_ION, 0);
        struct od_batt_low_input floor = in_v(OD_CAPACITY_EST_LI_ION, OD_BATT_LOW_FLOOR_MV - 1);
        CHECK(!feed(&s, &none, 5u));
        CHECK(!feed(&s, &zero, 5u));
        CHECK(!feed(&s, &floor, 5u));
        CHECK(s.low == 0u && s.strikes == 0u);
    }

    CASE("a sense fault between low samples resets the count");
    {
        struct od_batt_low_input low = in_v(OD_CAPACITY_EST_LI_ION, 3200);
        struct od_batt_low_input zero = in_v(OD_CAPACITY_EST_LI_ION, 0);
        CHECK(!feed(&s, &low, 2u));
        CHECK(!od_batt_low_update(&s, &zero));
        CHECK(s.strikes == 0u);
    }

    CASE("and does not clear a trip either");
    {
        struct od_batt_low_input low = in_v(OD_CAPACITY_EST_LI_ION, 3200);
        struct od_batt_low_input none = in_v(OD_CAPACITY_EST_LI_ION, -1);
        CHECK(feed(&s, &low, 3u));
        CHECK(od_batt_low_update(&s, &none));
    }
}

static void test_not_judged(void)
{
    struct od_batt_low_state s = {1, 0};
    struct od_batt_low_input in = in_v(OD_CAPACITY_EST_LI_ION, 3000);

    CASE("USB and solar power are never low, and clear the state");
    in.power_mode = OD_POWER_MODE_USB;
    CHECK(!od_batt_low_update(&s, &in));
    CHECK(s.low == 0u);
    in.power_mode = OD_POWER_MODE_SOLAR;
    CHECK(!feed(&s, &in, 5u));

    CASE("an unset estimator is never low");
    in = in_v(0u, 3000);
    s.low = 1u;
    CHECK(!feed(&s, &in, 5u));
    CHECK(s.low == 0u);

    CASE("NULL arguments are not low");
    CHECK(!od_batt_low_update(NULL, &in));
    CHECK(!od_batt_low_update(&s, NULL));
}

static void test_charging(void)
{
    struct od_batt_low_state s = {0, 0};
    struct od_batt_low_input in = in_v(OD_CAPACITY_EST_LI_ION, 3200);

    CASE("charging clears a trip on a rechargeable cell");
    CHECK(feed(&s, &in, 3u));
    in.charging = 1;
    CHECK(!od_batt_low_update(&s, &in));
    CHECK(s.low == 0u && s.strikes == 0u);

    CASE("unknown and not-charging do not");
    in.charging = 0;
    CHECK(feed(&s, &in, 3u));
    in.charging = -1;
    CHECK(od_batt_low_update(&s, &in));

    CASE("a lithium primary cell ignores the charge pin");
    {
        struct od_batt_low_state p = {0, 0};
        struct od_batt_low_input pin = in_v(OD_CAPACITY_EST_LITHIUM_PRIMARY, 2600);
        pin.charging = 1;
        CHECK(feed(&p, &pin, 3u));
    }
}

static void test_primary_latches(void)
{
    struct od_batt_low_state s = {0, 0};
    struct od_batt_low_input in = in_v(OD_CAPACITY_EST_LITHIUM_PRIMARY, 2600);

    CASE("a primary cell trips at its own curve");
    CHECK(feed(&s, &in, 3u));
    CASE("and stays tripped when the voltage rebounds at rest");
    in.voltage_mv = 2950;
    CHECK(feed(&s, &in, 5u));
    CASE("only a zeroed state (power-on reset) clears it");
    memset(&s, 0, sizeof s);
    CHECK(!od_batt_low_update(&s, &in));
}

static void test_gauge(void)
{
    struct od_batt_low_state s = {0, 0};
    struct od_batt_low_input in = in_v(OD_CAPACITY_EST_LI_ION, 3300);

    CASE("the gauge percentage wins over the voltage");
    in.soc = 20u;
    CHECK(!feed(&s, &in, 5u));
    in.soc = 5u;
    in.voltage_mv = -1;
    CHECK(feed(&s, &in, 3u));

    CASE("recovers at 10 %, not before");
    in.soc = 9u;
    CHECK(od_batt_low_update(&s, &in));
    in.soc = 10u;
    CHECK(!od_batt_low_update(&s, &in));

    CASE("a low percentage with the voltage at the recover level is an unlearned gauge");
    in.soc = 2u;
    in.voltage_mv = 3900;
    CHECK(!feed(&s, &in, 5u));
    CHECK(s.strikes == 0u);

    CASE("and the recover voltage also clears a gauge trip");
    in.voltage_mv = -1;
    CHECK(feed(&s, &in, 3u));
    in.voltage_mv = 3430;
    CHECK(!od_batt_low_update(&s, &in));

    CASE("a gauge reading above 100 is no gauge reading");
    in.soc = 101u;
    in.voltage_mv = 3300;
    CHECK(feed(&s, &in, 3u));
}

int main(void)
{
    test_thresholds();
    test_voltage_trip_and_recover();
    test_no_reading_never_trips();
    test_not_judged();
    test_charging();
    test_primary_latches();
    test_gauge();
    return OD_CHECK_REPORT_NONEMPTY("batt_low", 55u);
}
