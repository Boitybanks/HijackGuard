/*
 * test_domain.c - unit tests for the small pure modules.
 */
#include <string.h>

#include "alertq.h"
#include "boxin.h"
#include "geo.h"
#include "hg_config.h"
#include "occupancy.h"
#include "panic.h"
#include "safestop.h"
#include "test.h"
#include "threat.h"

static const hg_timing_t *cfg(void)
{
    return &HG_TIMING_DEMO;
}

/* ---- geo ---------------------------------------------------------------- */

static void test_haversine_known_distance(void)
{
    /* One degree of latitude is ~111.2 km anywhere on Earth. */
    CHECK_NEAR(hg_geo_distance_m(-26.0, 28.0, -27.0, 28.0), 111195.0, 50.0);
    CHECK_NEAR(hg_geo_distance_m(-26.2, 27.9, -26.2, 27.9), 0.0, 1e-6);
}

static void test_departure_uses_gps_when_both_ends_have_it(void)
{
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    s.gps_valid = true;
    s.lat = -26.2386;
    s.lon = 27.9065;
    s.odometer_m = 100.0;
    hg_anchor_t a = hg_anchor_here(&s);
    s.lat = -26.2296; /* ~1 km north */
    s.odometer_m = 5000.0; /* drove in circles: odometer must not count */
    CHECK_NEAR(hg_departure_m(&a, &s), 1000.8, 5.0);
}

static void test_departure_without_gps_is_conservative(void)
{
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    s.gps_valid = false;
    s.odometer_m = 1000.0;
    hg_anchor_t a = hg_anchor_here(&s);
    s.odometer_m = 1400.0;
    CHECK_NEAR(hg_departure_m(&a, &s), 200.0, 1e-6); /* half of 400 m road */
    hg_anchor_t unset;
    memset(&unset, 0, sizeof(unset));
    CHECK_NEAR(hg_departure_m(&unset, &s), 0.0, 1e-9);
}

/* ---- occupancy ---------------------------------------------------------- */

static const hg_profiles_t PROFILES = {
    .owner_kg = 68.0f, .family_kg = {0}, .n_family = 0, .tolerance_kg = 6.0f,
};

static void test_seat_bounce_is_ignored(void)
{
    hg_occupancy_t o;
    hg_occ_init(&o);
    float kg[HG_SEAT_COUNT] = {70.0f, 0.0f, 0.0f, 0.0f};
    hg_occ_edges_t e = hg_occ_update(&o, kg, 0, 500);
    CHECK_EQ(e.became_occupied, 0);
    kg[0] = 0.0f; /* bounce back before 500 ms */
    e = hg_occ_update(&o, kg, 200, 500);
    kg[0] = 70.0f;
    e = hg_occ_update(&o, kg, 300, 500);
    e = hg_occ_update(&o, kg, 700, 500);
    CHECK_EQ(e.became_occupied, 0); /* only 400 ms since the bounce */
    e = hg_occ_update(&o, kg, 800, 500);
    CHECK_EQ(e.became_occupied, 1u << HG_SEAT_DRIVER);
}

static void test_known_passenger_is_possible_owner(void)
{
    hg_occupancy_t o;
    hg_occ_init(&o);
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    s.seat_kg[HG_SEAT_DRIVER] = 68.0f;
    s.seat_kg[HG_SEAT_REAR_RIGHT] = 25.0f; /* a child, no profile */
    hg_occ_update(&o, s.seat_kg, 0, 0);
    hg_occ_mark_verified(&o);
    CHECK(hg_occ_possible_owner_inside(&o, &s, &PROFILES));
    s.seat_kg[HG_SEAT_REAR_RIGHT] = 0.0f; /* the child got out */
    hg_occ_update(&o, s.seat_kg, 1, 0);
    CHECK(!hg_occ_possible_owner_inside(&o, &s, &PROFILES));
    s.boot_person = true; /* boot radar sees someone */
    CHECK(hg_occ_possible_owner_inside(&o, &s, &PROFILES));
}

static void test_owner_weight_in_a_passenger_seat_counts(void)
{
    hg_occupancy_t o;
    hg_occ_init(&o);
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    s.seat_kg[HG_SEAT_DRIVER] = 68.0f;
    hg_occ_update(&o, s.seat_kg, 0, 0);
    hg_occ_mark_verified(&o);
    s.seat_kg[HG_SEAT_DRIVER] = 92.0f;    /* hijacker drives            */
    s.seat_kg[HG_SEAT_REAR_LEFT] = 69.0f; /* owner pushed into the back */
    hg_occ_update(&o, s.seat_kg, 1, 0);
    CHECK(hg_occ_possible_owner_inside(&o, &s, &PROFILES));

    s.seat_kg[HG_SEAT_REAR_LEFT] = 0.0f;
    s.seat_kg[HG_SEAT_FRONT] = 95.0f; /* a second hijacker, not a profile */
    hg_occ_update(&o, s.seat_kg, 2, 0);
    CHECK(!hg_occ_possible_owner_inside(&o, &s, &PROFILES));
}

/* ---- box-in ------------------------------------------------------------- */

static hg_sensors_t boxed_in(void)
{
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    s.speed_kmh = 0.0f;
    s.rear_gap_m = 1.5f;
    s.rear_stopped = true;
    s.people_from_rear = 2; /* got out of the car behind */
    return s;
}

static void test_boxin_needs_the_pattern_to_hold(void)
{
    hg_boxin_t b;
    hg_boxin_init(&b);
    hg_sensors_t s = boxed_in();
    CHECK(!hg_boxin_step(&b, &s, 0, cfg()));
    CHECK(!hg_boxin_step(&b, &s, 1000, cfg()));
    CHECK(hg_boxin_step(&b, &s, 1500, cfg()));
    CHECK(!hg_boxin_step(&b, &s, 1600, cfg())); /* reported once */
    CHECK(hg_boxin_recent(&b, 1600 + 59000, cfg()));
    CHECK(!hg_boxin_recent(&b, 1500 + 61000, cfg()));
}

static void test_boxin_ignores_traffic(void)
{
    hg_boxin_t b;
    hg_boxin_init(&b);
    hg_sensors_t s = boxed_in();
    s.people_from_rear = 0; /* a car behind at a robot, nobody got out */
    CHECK(!hg_boxin_step(&b, &s, 0, cfg()));
    CHECK(!hg_boxin_step(&b, &s, 5000, cfg()));
    s = boxed_in();
    s.speed_kmh = 20.0f; /* moving traffic */
    CHECK(!hg_boxin_step(&b, &s, 6000, cfg()));
    CHECK(!hg_boxin_step(&b, &s, 9000, cfg()));
}

/* ---- safe stop ---------------------------------------------------------- */

static void test_cap_falls_at_one_metre_per_second_squared(void)
{
    hg_safestop_t ss;
    hg_ss_begin(&ss, 60.0f);
    CHECK_NEAR(ss.cap_kmh, 60.0, 1e-6);
    hg_ss_step(&ss, 60.0f, 1000, 1000, cfg());
    CHECK_NEAR(ss.cap_kmh, 56.4, 1e-3);
    CHECK_NEAR(hg_ss_eta_s(60.0f, cfg()), 16.67, 0.01);
}

static void test_cap_cannot_be_banked_by_braking(void)
{
    hg_safestop_t ss;
    hg_ss_begin(&ss, 60.0f);
    hg_ss_step(&ss, 30.0f, 50, 50, cfg()); /* he braked hard to 30 */
    CHECK(ss.cap_kmh <= 30.0f);
}

static void test_stop_needs_a_hold_below_five(void)
{
    hg_safestop_t ss;
    hg_ss_begin(&ss, 10.0f);
    CHECK(!hg_ss_step(&ss, 4.0f, 50, 100, cfg()));
    CHECK(!hg_ss_step(&ss, 3.0f, 50, 900, cfg()));
    CHECK(!hg_ss_step(&ss, 6.0f, 50, 950, cfg())); /* rolled again */
    CHECK(!hg_ss_step(&ss, 2.0f, 50, 1000, cfg()));
    CHECK(hg_ss_step(&ss, 1.0f, 50, 2000, cfg()));
}

/* ---- panic -------------------------------------------------------------- */

static void test_short_press_alerts_but_never_sprays(void)
{
    hg_panic_t p;
    hg_panic_init(&p);
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    hg_panic_result_t r = hg_panic_step(&p, true, false, &s, 0, cfg());
    CHECK(r.pressed);
    CHECK(!r.spray);
    r = hg_panic_step(&p, false, false, &s, 1900, cfg());
    CHECK(!r.spray);
    r = hg_panic_step(&p, false, true, &s, 1950, cfg());
    CHECK(!r.spray);
    r = hg_panic_step(&p, false, false, &s, 5000, cfg());
    CHECK(!r.spray);
    CHECK(p.latched);
}

static void test_two_second_hold_sprays_once(void)
{
    hg_panic_t p;
    hg_panic_init(&p);
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    hg_panic_step(&p, true, false, &s, 0, cfg());
    hg_panic_result_t r = hg_panic_step(&p, false, false, &s, 2000, cfg());
    CHECK(r.spray);
    r = hg_panic_step(&p, false, false, &s, 4000, cfg());
    CHECK(!r.spray);
}

/* ---- alert queue -------------------------------------------------------- */

static hg_alert_t alert(hg_alert_kind_t k, hg_severity_t sev, uint64_t t)
{
    hg_alert_t a;
    memset(&a, 0, sizeof(a));
    a.kind = k;
    a.sev = sev;
    a.t_ms = t;
    return a;
}

static void test_queue_is_fifo(void)
{
    hg_alertq_t q;
    hg_alertq_init(&q);
    hg_alert_t a1 = alert(HG_ALERT_PANIC, HG_SEV_CRITICAL, 1);
    hg_alert_t a2 = alert(HG_ALERT_HIJACK_CONFIRMED, HG_SEV_CRITICAL, 2);
    hg_alertq_push(&q, &a1);
    hg_alertq_push(&q, &a2);
    hg_alert_t out;
    CHECK(hg_alertq_pop(&q, &out));
    CHECK_EQ(out.t_ms, 1);
    CHECK(hg_alertq_pop(&q, &out));
    CHECK_EQ(out.t_ms, 2);
    CHECK(!hg_alertq_pop(&q, &out));
}

static void test_queue_drops_locations_before_safety_alerts(void)
{
    hg_alertq_t q;
    hg_alertq_init(&q);
    hg_alert_t panic = alert(HG_ALERT_PANIC, HG_SEV_CRITICAL, 0);
    hg_alertq_push(&q, &panic);
    for (uint64_t i = 1; i < HG_ALERTQ_CAP; i++) {
        hg_alert_t loc = alert(HG_ALERT_LOCATION, HG_SEV_INFO, i);
        hg_alertq_push(&q, &loc);
    }
    CHECK_EQ(hg_alertq_count(&q), HG_ALERTQ_CAP);
    hg_alert_t stop = alert(HG_ALERT_STOPPED, HG_SEV_CRITICAL, 99);
    CHECK(hg_alertq_push(&q, &stop));
    hg_alert_t out;
    hg_alertq_pop(&q, &out);
    CHECK_EQ(out.kind, HG_ALERT_PANIC); /* the panic survived */
    bool found_stop = false;
    while (hg_alertq_pop(&q, &out)) {
        found_stop = found_stop || out.kind == HG_ALERT_STOPPED;
    }
    CHECK(found_stop);
}

static void test_queue_full_of_critical_keeps_the_first(void)
{
    hg_alertq_t q;
    hg_alertq_init(&q);
    for (uint64_t i = 0; i < HG_ALERTQ_CAP + 5; i++) {
        hg_alert_t a = alert(HG_ALERT_HIJACK_CONFIRMED, HG_SEV_CRITICAL, i);
        hg_alertq_push(&q, &a);
    }
    hg_alert_t out;
    hg_alertq_pop(&q, &out);
    CHECK_EQ(out.t_ms, 0);
    hg_alert_t loc = alert(HG_ALERT_LOCATION, HG_SEV_INFO, 1000);
    while (hg_alertq_count(&q) < HG_ALERTQ_CAP) {
        hg_alertq_push(&q, &out);
    }
    CHECK(!hg_alertq_push(&q, &loc)); /* never evicts a safety alert */
}

/* ---- threat: no single clue decides --------------------------------------- */

static hg_sensors_t street(uint8_t masked, uint8_t armed)
{
    hg_sensors_t s;
    memset(&s, 0, sizeof(s));
    s.outside_masked = masked;
    s.outside_armed = armed;
    return s;
}

static void test_one_clue_is_never_enough(void)
{
    hg_sensors_t s = street(0, 0);
    CHECK_EQ(hg_threat_vision_clues(true, &s), HG_CLUE_BOXIN);
    CHECK(!hg_threat_possible(hg_threat_vision_clues(true, &s)));
    s = street(2, 0);
    CHECK(!hg_threat_possible(hg_threat_vision_clues(false, &s)));
    s = street(0, 1);
    CHECK(!hg_threat_possible(hg_threat_vision_clues(false, &s)));
}

static void test_clues_together_mean_possible_hijack(void)
{
    hg_sensors_t s = street(2, 0);
    CHECK(hg_threat_possible(hg_threat_vision_clues(true, &s)));  /* box-in + balaclavas */
    s = street(2, 1);
    CHECK(hg_threat_possible(hg_threat_vision_clues(false, &s))); /* balaclavas + gun   */
    s = street(0, 1);
    CHECK(hg_threat_possible(hg_threat_vision_clues(true, &s)));  /* box-in + gun       */
    s = street(2, 1);
    CHECK_EQ(hg_threat_vision_clues(true, &s),
             HG_CLUE_BOXIN | HG_CLUE_MASKED | HG_CLUE_WEAPON);
}

static void test_other_clues_do_not_count_as_vision(void)
{
    /* Weight, panic and a wrong thumb are clues too, but only what the
     * cameras saw decides "possible hijacking in progress". */
    CHECK(!hg_threat_possible(HG_CLUE_BOXIN | HG_CLUE_NEW_WEIGHT));
    CHECK(!hg_threat_possible(HG_CLUE_PANIC | HG_CLUE_WRONG_THUMB));
}

static void test_clue_names_for_the_report(void)
{
    CHECK(strcmp(hg_clue_name(HG_CLUE_WEAPON), "weapon seen") == 0);
    CHECK(strcmp(hg_clue_name(HG_CLUE_WRONG_THUMB), "wrong fingerprint") == 0);
    CHECK(hg_clue_name(0) == NULL);
}

static void test_timing_lookup(void)
{
    CHECK(hg_timing_by_name("demo") == &HG_TIMING_DEMO);
    CHECK(hg_timing_by_name("real") == &HG_TIMING_REAL);
    CHECK(hg_timing_by_name("fast") == NULL);
    CHECK(HG_TIMING_REAL.departure_dist_m >= 1000.0f);
    CHECK(HG_TIMING_REAL.stop_start_max_kmh <= 80.0f);
}

void suite_domain(void)
{
    RUN(test_haversine_known_distance);
    RUN(test_departure_uses_gps_when_both_ends_have_it);
    RUN(test_departure_without_gps_is_conservative);
    RUN(test_seat_bounce_is_ignored);
    RUN(test_known_passenger_is_possible_owner);
    RUN(test_owner_weight_in_a_passenger_seat_counts);
    RUN(test_boxin_needs_the_pattern_to_hold);
    RUN(test_boxin_ignores_traffic);
    RUN(test_cap_falls_at_one_metre_per_second_squared);
    RUN(test_cap_cannot_be_banked_by_braking);
    RUN(test_stop_needs_a_hold_below_five);
    RUN(test_short_press_alerts_but_never_sprays);
    RUN(test_two_second_hold_sprays_once);
    RUN(test_queue_is_fifo);
    RUN(test_queue_drops_locations_before_safety_alerts);
    RUN(test_queue_full_of_critical_keeps_the_first);
    RUN(test_one_clue_is_never_enough);
    RUN(test_clues_together_mean_possible_hijack);
    RUN(test_other_clues_do_not_count_as_vision);
    RUN(test_clue_names_for_the_report);
    RUN(test_timing_lookup);
}
