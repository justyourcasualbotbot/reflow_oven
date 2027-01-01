/**
 * @file profile_engine.c
 * @brief Reflow profile rules, built-in profiles, and the segment state machine (P3.S2.T1).
 */
#include <stddef.h>

#include <profile_engine.h>

/* Starter profiles (lead decision, 2026-12-27). General values for the alloy: the paste's own
 * datasheet wins, and they still have to be proven in the real oven. */
static const ws_profile_t k_builtin[] = {
    {
        .id = WS_PROFILE_ID_SAC305, /* melts at 217 C */
        .segment_count = 3u,
        .name = "SAC305",
        .segments = {
            { .target_centi_c = 15000, .ramp_centi_c_per_s = 150u, .phase = WS_PHASE_PREHEAT },
            { .target_centi_c = 18000, .ramp_centi_c_per_s = 33u, .phase = WS_PHASE_SOAK },
            { .target_centi_c = 24000,
              .ramp_centi_c_per_s = 120u,
              .hold_s = 10u,
              .phase = WS_PHASE_REFLOW },
        },
    },
    {
        .id = WS_PROFILE_ID_SN63PB37, /* melts at 183 C */
        .segment_count = 3u,
        .name = "Sn63Pb37",
        .segments = {
            { .target_centi_c = 14000, .ramp_centi_c_per_s = 150u, .phase = WS_PHASE_PREHEAT },
            { .target_centi_c = 16000, .ramp_centi_c_per_s = 25u, .phase = WS_PHASE_SOAK },
            { .target_centi_c = 21000,
              .ramp_centi_c_per_s = 120u,
              .hold_s = 10u,
              .phase = WS_PHASE_REFLOW },
        },
    },
};

bool ws_profile_limits_valid(const ws_profile_limits_t *limits)
{
    return limits != NULL && limits->cool_done_centi_c > 0 &&
           limits->max_target_centi_c > limits->cool_done_centi_c &&
           limits->min_ramp_centi_c_per_s != 0u &&
           limits->max_ramp_centi_c_per_s >= limits->min_ramp_centi_c_per_s &&
           limits->arrive_tol_centi_c >= 0 && limits->arrive_timeout_ms != 0u &&
           limits->cool_timeout_ms != 0u;
}

static bool s_name_valid(const char *name)
{
    for (size_t i = 0u; i < WS_PROFILE_NAME_SIZE; ++i) {
        if (name[i] == '\0') {
            return i > 0u;
        }
        if (name[i] < ' ' || name[i] > '~') {
            return false;
        }
    }
    return false; /* not terminated */
}

bool ws_profile_is_valid(const ws_profile_t *profile, const ws_profile_limits_t *limits)
{
    if (profile == NULL || !ws_profile_limits_valid(limits) || profile->segment_count == 0u ||
        profile->segment_count > WS_PROFILE_MAX_SEGMENTS || !s_name_valid(profile->name)) {
        return false;
    }
    /* A target at or below the cool-down temperature would complete the run without cooling. */
    ws_temp_centi_c_t lowest = limits->cool_done_centi_c + 1;
    for (uint8_t i = 0u; i < profile->segment_count; ++i) {
        const ws_profile_segment_t *seg = &profile->segments[i];
        if (seg->phase < (uint8_t)WS_PHASE_PREHEAT || seg->phase > (uint8_t)WS_PHASE_REFLOW ||
            seg->target_centi_c < lowest || seg->target_centi_c > limits->max_target_centi_c ||
            seg->ramp_centi_c_per_s < limits->min_ramp_centi_c_per_s ||
            seg->ramp_centi_c_per_s > limits->max_ramp_centi_c_per_s ||
            seg->hold_s > limits->max_hold_s) {
            return false;
        }
        lowest = seg->target_centi_c;
    }
    return true;
}

const ws_profile_t *ws_profile_builtin(uint8_t id)
{
    for (size_t i = 0u; i < sizeof(k_builtin) / sizeof(k_builtin[0]); ++i) {
        if (k_builtin[i].id == id) {
            return &k_builtin[i];
        }
    }
    return NULL;
}

bool ws_profile_builtins_valid(const ws_profile_limits_t *limits)
{
    for (size_t i = 0u; i < sizeof(k_builtin) / sizeof(k_builtin[0]); ++i) {
        if (!ws_profile_is_valid(&k_builtin[i], limits)) {
            return false;
        }
    }
    return true;
}

static bool s_cooling(const ws_profile_engine_t *eng)
{
    return eng->segment_index >= eng->profile.segment_count;
}

static uint32_t s_ramp_ms(ws_temp_centi_c_t from_centi_c, ws_temp_centi_c_t to_centi_c,
                          uint16_t ramp_centi_c_per_s)
{
    const int64_t climb = (int64_t)to_centi_c - (int64_t)from_centi_c;
    return (climb > 0) ? (uint32_t)((climb * INT64_C(1000)) / (int64_t)ramp_centi_c_per_s) : 0u;
}

/** Ramp to the target of the current segment, starting now. */
static void s_start_ramp(ws_profile_engine_t *eng, ws_temp_centi_c_t from_centi_c,
                         ws_time_ms_t now_ms)
{
    const ws_profile_segment_t *seg = &eng->profile.segments[eng->segment_index];
    eng->segment_start_ms = now_ms;
    eng->holding = false;
    /* Already hotter than the target (restart in a warm oven): there is nothing to ramp. */
    eng->ramp_from_centi_c =
        (from_centi_c < seg->target_centi_c) ? from_centi_c : seg->target_centi_c;
    eng->ramp_ms = s_ramp_ms(eng->ramp_from_centi_c, seg->target_centi_c, seg->ramp_centi_c_per_s);
    eng->setpoint_centi_c = eng->ramp_from_centi_c;
}

static void s_enter_segment(ws_profile_engine_t *eng, uint8_t index, ws_temp_centi_c_t from_centi_c,
                            ws_time_ms_t now_ms)
{
    eng->segment_index = index;
    eng->overridden = false;
    eng->hold_done_ms = 0u;
    eng->segment_entered_ms = now_ms;
    if (s_cooling(eng)) {
        eng->segment_start_ms = now_ms;
        eng->holding = false;
        eng->ramp_ms = 0u;
        eng->setpoint_centi_c = eng->limits.cool_done_centi_c;
        return;
    }
    const ws_profile_segment_t *seg = &eng->profile.segments[index];
    eng->segment_budget_ms =
        s_ramp_ms(from_centi_c, eng->limits.max_target_centi_c, seg->ramp_centi_c_per_s) +
        eng->limits.arrive_timeout_ms + ((uint32_t)seg->hold_s * 1000u);
    s_start_ramp(eng, from_centi_c, now_ms);
}

/** Aim the current segment at another target without giving it a fresh start. */
static void s_retarget(ws_profile_engine_t *eng, ws_temp_centi_c_t target_centi_c,
                       ws_temp_centi_c_t temp_centi_c, ws_time_ms_t now_ms)
{
    if (eng->holding) {
        eng->hold_done_ms += (uint32_t)(now_ms - eng->hold_start_ms);
    }
    eng->profile.segments[eng->segment_index].target_centi_c = target_centi_c;
    s_start_ramp(eng, temp_centi_c, now_ms);
}

ws_oven_control_error_t ws_profile_engine_start(ws_profile_engine_t *eng,
                                                const ws_profile_limits_t *limits,
                                                const ws_profile_t *profile,
                                                ws_temp_centi_c_t temp_centi_c, ws_time_ms_t now_ms)
{
    if (eng == NULL) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "NULL engine", "profile_engine.start");
    }
    if (eng->active) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                      WS_SEVERITY_RECOVERABLE, "a run is already active", "profile_engine.start");
    }
    if (!ws_profile_is_valid(profile, limits)) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_PROFILE_INVALID,
                      WS_SEVERITY_RECOVERABLE, "profile is outside the limits",
                      "profile_engine.start");
    }
    eng->limits = *limits;
    eng->profile = *profile;
    eng->run_start_ms = now_ms;
    eng->peak_centi_c = temp_centi_c;
    s_enter_segment(eng, 0u, temp_centi_c, now_ms);
    eng->active = true;
    return WS_ERR_OK(ws_oven_control_error_t);
}

static ws_profile_step_t s_step_cooling(ws_profile_engine_t *eng, ws_temp_centi_c_t temp_centi_c,
                                        ws_time_ms_t now_ms)
{
    if (temp_centi_c <= eng->limits.cool_done_centi_c) {
        eng->active = false;
        return WS_PROFILE_STEP_COMPLETED;
    }
    if ((uint32_t)(now_ms - eng->segment_start_ms) >= eng->limits.cool_timeout_ms) {
        eng->active = false;
        return WS_PROFILE_STEP_COOL_TIMEOUT;
    }
    return WS_PROFILE_STEP_NONE;
}

ws_profile_step_t ws_profile_engine_step(ws_profile_engine_t *eng, ws_temp_centi_c_t temp_centi_c,
                                         ws_time_ms_t now_ms)
{
    if (eng == NULL || !eng->active) {
        return WS_PROFILE_STEP_NONE;
    }
    if (temp_centi_c > eng->peak_centi_c) {
        eng->peak_centi_c = temp_centi_c;
    }
    if (s_cooling(eng)) {
        return s_step_cooling(eng, temp_centi_c, now_ms);
    }

    const ws_profile_segment_t *seg = &eng->profile.segments[eng->segment_index];
    /* In practice only overrides run out of time. A normal segment to the highest target that
     * arrives at the very end of the allowed lateness can lose the last moment of its hold. */
    const bool out_of_time = (uint32_t)(now_ms - eng->segment_entered_ms) >= eng->segment_budget_ms;
    if (!eng->holding) {
        const uint32_t elapsed_ms = (uint32_t)(now_ms - eng->segment_start_ms);
        if (elapsed_ms < eng->ramp_ms && !out_of_time) {
            const int64_t climbed =
                ((int64_t)elapsed_ms * (int64_t)seg->ramp_centi_c_per_s) / INT64_C(1000);
            eng->setpoint_centi_c = (ws_temp_centi_c_t)(eng->ramp_from_centi_c + climbed);
            return WS_PROFILE_STEP_NONE;
        }
        eng->setpoint_centi_c = seg->target_centi_c;
        if (temp_centi_c < seg->target_centi_c - eng->limits.arrive_tol_centi_c) {
            if (elapsed_ms - eng->ramp_ms >= eng->limits.arrive_timeout_ms || out_of_time) {
                eng->active = false;
                return WS_PROFILE_STEP_TOO_SLOW;
            }
            return WS_PROFILE_STEP_NONE;
        }
        eng->holding = true;
        eng->hold_start_ms = now_ms;
    }
    const uint32_t held_ms = eng->hold_done_ms + (uint32_t)(now_ms - eng->hold_start_ms);
    if (held_ms < (uint32_t)seg->hold_s * 1000u && !out_of_time) {
        return WS_PROFILE_STEP_NONE;
    }
    /* Never ramp from below the oven: that would only switch the heat off for a while. */
    const ws_temp_centi_c_t from =
        (temp_centi_c > seg->target_centi_c) ? temp_centi_c : seg->target_centi_c;
    s_enter_segment(eng, (uint8_t)(eng->segment_index + 1u), from, now_ms);
    return WS_PROFILE_STEP_SEGMENT_CHANGED;
}

static ws_oven_control_error_t s_no_heating_segment(const char *source)
{
    return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                  WS_SEVERITY_RECOVERABLE, "nothing to override now", source);
}

ws_oven_control_error_t ws_profile_engine_override(ws_profile_engine_t *eng,
                                                   ws_temp_centi_c_t target_centi_c,
                                                   ws_temp_centi_c_t temp_centi_c,
                                                   ws_time_ms_t now_ms)
{
    if (!ws_profile_engine_wants_heat(eng)) {
        return s_no_heating_segment("profile_engine.override");
    }
    if (target_centi_c <= eng->limits.cool_done_centi_c ||
        target_centi_c > eng->limits.max_target_centi_c) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE,
                      WS_SEVERITY_RECOVERABLE, "override target is outside the limits",
                      "profile_engine.override");
    }
    if (!eng->overridden) {
        eng->profile_target_centi_c = ws_profile_engine_target(eng);
        eng->overridden = true;
    }
    s_retarget(eng, target_centi_c, temp_centi_c, now_ms);
    return WS_ERR_OK(ws_oven_control_error_t);
}

ws_oven_control_error_t ws_profile_engine_clear_override(ws_profile_engine_t *eng,
                                                         ws_temp_centi_c_t temp_centi_c,
                                                         ws_time_ms_t now_ms)
{
    if (!ws_profile_engine_wants_heat(eng) || !eng->overridden) {
        return s_no_heating_segment("profile_engine.clear_override");
    }
    s_retarget(eng, eng->profile_target_centi_c, temp_centi_c, now_ms);
    eng->overridden = false;
    return WS_ERR_OK(ws_oven_control_error_t);
}

void ws_profile_engine_abort(ws_profile_engine_t *eng)
{
    if (eng != NULL) {
        eng->active = false;
    }
}

ws_profile_phase_t ws_profile_engine_phase(const ws_profile_engine_t *eng)
{
    if (eng == NULL || !eng->active) {
        return WS_PHASE_NONE;
    }
    return s_cooling(eng) ? WS_PHASE_COOL
                          : (ws_profile_phase_t)eng->profile.segments[eng->segment_index].phase;
}

bool ws_profile_engine_wants_heat(const ws_profile_engine_t *eng)
{
    return eng != NULL && eng->active && !s_cooling(eng);
}

ws_temp_centi_c_t ws_profile_engine_target(const ws_profile_engine_t *eng)
{
    if (eng == NULL || !eng->active) {
        return 0;
    }
    return s_cooling(eng) ? eng->limits.cool_done_centi_c
                          : eng->profile.segments[eng->segment_index].target_centi_c;
}
