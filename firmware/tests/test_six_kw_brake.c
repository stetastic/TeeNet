#include "charge_voltage.h"
#include "six_kw_brake.h"
#include <assert.h>
#include <stdio.h>

/* Inputs to the actual Shelly section of the UART current reply. */
static settings_t settings;
static six_kw_brake_t six_brake;
static charge_voltage_t wallbox_voltage;
static uint32_t wallbox_meter_revision = 1;
static uint8_t req[6] = {1, 3, 0x50, 0x0c, 0, 6};
static int64_t actual_at, meter_at, power_at;
static float actual_a[3];
static bool private_smoothed, phase_test_active, phase_idle_inhibit, phase_startup, holding;
static bool wifi_online = true, wallbox_ready = true, control_ready = true, wired_backup, grid_backup;
static struct { bool configured; } evcc_control;
static struct { bool active; } charge_plan;
static struct { bool stable; } evu_contact;
static enum { PHASE_READY, PHASE_MOVING } phase_state;

static bool wallbox_control_ready_locked(int64_t now) { (void)now; return control_ready; }
static bool wired_backup_locked(int64_t now) { (void)now; return wired_backup; }
static bool grid_backup_requested_locked(int64_t now) { (void)now; return grid_backup; }

static float reply(int64_t report_now, float request, float currents[3]) {
#include "six_kw_uart_actual.inc"
    return six_delta;
}

static void meter_sample(int64_t at, float amps) {
    actual_at = meter_at = power_at = at;
    for (unsigned p = 0; p < 3; ++p) actual_a[p] = amps;
    const float volts[] = {235, 235, 235};
    charge_voltage_sample(&wallbox_voltage, volts, true, wallbox_meter_revision, at);
}

static float step(int64_t now, int64_t sample_at, float target, float amps, float normal) {
    meter_sample(sample_at, amps);
    settings.manual_current_a = target;
    float currents[] = {normal, normal, normal};
    float delta = reply(now, target, currents);
    for (unsigned p = 0; p < 3; ++p) {
        assert(currents[p] <= normal && currents[p] >= normal - .6001f);
        assert(currents[p] >= fminf(normal, 32.8f) - .0001f);
        assert(fabsf(delta - (normal - currents[p])) < .0001f);
    }
    return delta;
}

static void descending(void) {
    six_brake = (six_kw_brake_t){0};
    assert(step(1000, 1000, 16, 16, 33) == 0);
    assert(step(3000, 3000, 8.5f, 16, 35) == 0);
    assert(step(5000, 5000, 8.5f, 14.5f, 35) == 0);
    assert(step(7000, 7000, 8.5f, 13, 35) == 0);
    assert(step(9000, 9000, 8.5f, 12, 35) == 0);
}

static void bounded_release(void) {
    descending();
    assert(step(11000, 11000, 8.5f, 10.5f, 35) > .59f);
    assert(step(12000, 11000, 8.5f, 10.5f, 32) == 0); /* Never alter an increase. */
    int64_t deadline = six_brake.cap_until;
    assert(step(13000, 11000, 8.5f, 10.5f, 35) > 0 && six_brake.cap_until == deadline);
    assert(step(14000, 11000, 8.5f, 10.5f, 35) == 0); /* Stale meter sample. */

    descending();
    assert(step(11000, 11000, 8.5f, 10.5f, 35) > 0);
    assert(step(13000, 13000, 8.5f, 10.5f, 35) > 0);
    assert(step(15000, 15000, 8.5f, 10.5f, 35) > 0);
    assert(step(17000, 17000, 8.5f, 10.5f, 35) == 0); /* A plateau cannot renew the correction. */

    descending();
    assert(step(11000, 11000, 8.5f, 10.5f, 35) > 0);
    assert(step(13000, 13000, 8.5f, 11, 35) == 0); /* Rising current. */
    assert(step(15000, 15000, 8.5f, 8.5f, 34) == 0);
    descending();
    assert(step(11000, 11000, 9.5f, 10.5f, 35) == 0); /* Different kW target. */
    descending();
    assert(step(11000, 11000, 0, 10.5f, 49) == 0);
    descending();
    assert(step(11000, 11000, 8.5f, 10.5f, 35) > 0);
    holding = true;
    assert(step(12000, 12000, 8.5f, 10.5f, 35) == 0);
    holding = false;
    assert(step(13000, 13000, 8.5f, 10.4f, 35) == 0); /* No old correction after recovery. */
    six_brake = (six_kw_brake_t){0};
    for (int t = 1000; t <= 10000; t += 1000)
        assert(step(t, t, 8.5f, 16 - t * .0006f, 35) == 0); /* Cold start. */
}

static void expect_unchanged(six_kw_brake_t before, float normal) {
    six_brake = before;
    float currents[] = {normal, normal, normal};
    assert(reply(11000, 8.5f, currents) == 0);
    for (unsigned p = 0; p < 3; ++p) assert(currents[p] == normal);
}

static void authorization_and_freshness(void) {
    descending();
    meter_sample(11000, 10.5f);
    six_kw_brake_t ready = six_brake;
    float normal[] = {35, 35, 35};
    assert(reply(11000, 8.5f, normal) > .59f); /* Positive control for every exclusion below. */

    bool *guards[] = {
        &settings.enabled, &settings.shell_http_control_enabled, &settings.external_mode_input_enabled,
        &settings.grid_guard_enabled, &evcc_control.configured, &charge_plan.active, &private_smoothed,
        &phase_test_active, &phase_idle_inhibit, &phase_startup, &holding, &wired_backup, &grid_backup,
        &wifi_online, &wallbox_ready, &control_ready
    };
    for (size_t i = 0; i < sizeof(guards) / sizeof(*guards); ++i) {
        *guards[i] = !*guards[i];
        expect_unchanged(ready, 35);
        *guards[i] = !*guards[i];
    }
    settings.evu_input_enabled = evu_contact.stable = true;
    expect_unchanged(ready, 35);
    settings.evu_input_enabled = evu_contact.stable = false;
    phase_state = PHASE_MOVING; expect_unchanged(ready, 35); phase_state = PHASE_READY;
    settings.mode = MODE_PV; expect_unchanged(ready, 35); settings.mode = MODE_MANUAL;
    settings.manual_phases = 1; expect_unchanged(ready, 35); settings.manual_phases = 3;
    settings.charge_phases = 1; expect_unchanged(ready, 35); settings.charge_phases = 3;
    strcpy(settings.wallbox_meter_type, "xemex"); expect_unchanged(ready, 35);
    strcpy(settings.wallbox_meter_type, "shelly_gen2");
    --power_at; expect_unchanged(ready, 35); ++power_at;
    --meter_at; expect_unchanged(ready, 35); ++meter_at;
    --wallbox_voltage.at; expect_unchanged(ready, 35); ++wallbox_voltage.at;
    ++wallbox_meter_revision; expect_unchanged(ready, 35); --wallbox_meter_revision;
    wallbox_voltage.value[1] = 0; expect_unchanged(ready, 35); wallbox_voltage.value[1] = 235;
    settings.manual_current_a = 9; expect_unchanged(ready, 35); settings.manual_current_a = 8.5f;
    settings.power_factor = .87f; expect_unchanged(ready, 35); settings.power_factor = 1;
    actual_a[1] = 11.5f; expect_unchanged(ready, 35);
    actual_a[1] = NAN; expect_unchanged(ready, 35);
    actual_a[1] = 10.5f; expect_unchanged(ready, 49); /* Existing stop report. */
    for (unsigned i = 0; i < sizeof(req); ++i) {
        req[i] ^= 1;
        expect_unchanged(ready, 35);
        assert(six_brake.last_request == ready.last_request && six_brake.last_sample == ready.last_sample);
        assert(six_brake.step_at == ready.step_at && six_brake.cap_until == ready.cap_until);
        req[i] ^= 1;
    }
}

int main(void) {
    settings_defaults(&settings);
    settings.mode = MODE_MANUAL;
    settings.enabled = true;
    settings.manual_phases = settings.charge_phases = 3;
    settings.wallbox_address = req[0];
    settings.grid_limit_a = 32;
    settings.max_charge_a = 16;
    settings.current_offset_a = .8f;
    settings.power_factor = 1;
    strcpy(settings.wallbox_meter_type, "shelly_gen2");
    bounded_release();
    authorization_and_freshness();
    puts("PASS: real Shelly UART down-step, bounded release, unchanged starts, current freshness and protection priority");
}
