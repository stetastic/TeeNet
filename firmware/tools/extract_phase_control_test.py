"""Exercise the application's real charge gates and idle-resume conditions."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / 'main/app.c').read_text(encoding='utf-8')
vehicle_start = source.index('static bool phase_single_allowed_locked(int64_t now){')
vehicle_end = source.index('#include "phase_mqtt_runtime.inc"', vehicle_start)
pv_start = source.index('static void arm_wired_backup_locked(int64_t now){')
pv_end = source.index('static bool house_currents_ready_locked', pv_start)
target_start = source.index('static float unlatched_target_locked(int64_t now) {')
target_end = source.index('static void mode_transition_locked', target_start)
resume_start = source.index('        if(phase_idle_inhibit && next.enabled &&')
resume_end = source.index('\n\n', resume_start)
http_ready = source.index('static bool http_regulation_ready_locked(int64_t now) {')
fragment = source[vehicle_start:vehicle_end]
fragment += source[http_ready:source.index('static bool control_currents_locked', http_ready)]
fragment += source[pv_start:pv_end] + source[target_start:target_end]
uart = source.index('        int64_t report_now=now_ms();')
fragment += 'static float uart_request_locked(void){\n' + source[uart:source.index('        control_report(', uart)] + 'return request;\n}\n'
tick = source.index('        http_transport_step_locked(now);')
fragment += 'static void http_tick_locked(int64_t now){\n' + source[tick:source.index('        float policy_a[3];', tick)] + '}\n'
fragment += 'static void idle_resume_command(settings_t next,bool restart) {\n'
fragment += source[resume_start:resume_end] + '\n}\n'
evcc_source = (root / 'main/evcc_http.inc').read_text(encoding='utf-8')
ready_start = evcc_source.index('static bool evcc_ready_locked(int64_t now) {')
ready_end = evcc_source.index('static esp_err_t evcc_config_get', ready_start)
release_start = evcc_source.index('static esp_err_t evcc_release_post(httpd_req_t *req) {')
fragment += evcc_source[ready_start:ready_end] + evcc_source[release_start:]
(root / 'tests/phase_control_actual.inc').write_text(fragment, encoding='utf-8')
