/*
 * safestop.c - I bring a hijacked car to rest the way a tired engine
 * would: smoothly, with hazards on, never with a jolt. I only lower a
 * speed cap. I never touch the brakes or the steering, so the person
 * driving always keeps full control of where the car goes.
 */
#include "safestop.h"

void hg_ss_begin(hg_safestop_t *ss, float speed_kmh)
{
    ss->cap_kmh = (speed_kmh > 0.0f) ? speed_kmh : 0.0f;
    ss->below = false;
    ss->below_since = 0;
}

static float min_f(float a, float b)
{
    return (a < b) ? a : b;
}

bool hg_ss_step(hg_safestop_t *ss, float speed_kmh, uint32_t dt_ms,
                uint64_t now_ms, const hg_timing_t *cfg)
{
    float step = cfg->stop_decel_kmh_s * ((float)dt_ms / 1000.0f);
    float next = min_f(ss->cap_kmh, speed_kmh) - step;
    ss->cap_kmh = (next > 0.0f) ? next : 0.0f;

    if (speed_kmh >= cfg->stop_speed_kmh) {
        ss->below = false;
        return false;
    }
    if (!ss->below) {
        ss->below = true;
        ss->below_since = now_ms;
    }
    return now_ms - ss->below_since >= cfg->stop_hold_ms;
}

float hg_ss_eta_s(float speed_kmh, const hg_timing_t *cfg)
{
    if (speed_kmh <= 0.0f || cfg->stop_decel_kmh_s <= 0.0f) {
        return 0.0f;
    }
    return speed_kmh / cfg->stop_decel_kmh_s;
}
