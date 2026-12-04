param([string[]]$Only = @())
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$workspaceRoot = Split-Path $projectRoot -Parent
Set-Location $projectRoot
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $workspaceRoot 'toolcache\zig-global-cache'
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $workspaceRoot 'toolcache\zig-local-cache'
$compiler = Join-Path $workspaceRoot 'toolcache\zig\zig-windows-x86_64-0.13.0\zig.exe'
$jsonDir = Join-Path $workspaceRoot 'toolcache\esp-idf\v5.3.2\esp-idf\components\json\cJSON'
foreach ($extraSuite in @('config_storage','ota_gate')) {
 if ($Only.Count -eq 0 -or $extraSuite -in $Only) {
    & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' "tools/extract_${extraSuite}_test.py"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $compiler cc -target wasm32-wasi -std=c17 -Wall -Wextra -Werror -DCJSON_NESTING_LIMIT=16 -I main -I $jsonDir main/ems_core.c main/shelly_phase.c main/expert_params.c (Join-Path $jsonDir 'cJSON.c') "tests/test_$extraSuite.c" -o "tests/test_$extraSuite.wasm"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    node tools/run_wasi_test.cjs "tests/test_$extraSuite.wasm"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
 }
}
foreach ($suite in @('six_kw_brake','shell_http_runtime','charge_limits','wallbox_modbus_session','tcp_pcb_diagnostic','shell_http_control','shell_http_trial_api','http_display_estimate','normal_offset_trial','control_revision','diagnostic_http','energy_persistence','history_memory','daily_storage','expert_standards','soc_goal','meter_hold','charge_curve','low_current','phase_simple','phase_simple_atom','charge_voltage','sdkconfig','sdkconfig_atom','sungrow','sungrow_network','phase_voltage','session_storage','charge_counter','vehicle_storage','vehicle_config_http','vehicle_plan_http','vehicle_runtime','vehicles','personal_voltage','gpio_relay','upgrade_compat','heatpump','telemetry','telemetry_worker','phase_setup','assets','appearance','boot_check','http_encoding','gpio','gpio_atom','gpio_http','core','pv','battery_regression','energy_profiles','runtime','restart','review','sessions','calibration','hardware','hardware_atom','features','huawei','huawei_reader','network','grid_fallback','fixed_phase','basic_mode','priority','support','support_atom','em24','opendtu','github_release','github_release_atom','evcc','rs485','rs485_io','bounded_socket','control_storage','expert_storage','wallbox_network','phase_status','phase_controller','phase_mqtt','phase_mqtt_storage','http_json','http_post_guard','storage_reset','session_snapshot','xemex_two','mqtt_input','phase_output_network','shelly_phase','json_memory','status_profile','config_apply','plan_http','terms','expert')) {
    if ($Only.Count -gt 0 -and $suite -notin $Only) { continue }
    $baseSuite = $suite -replace '_atom$',''
    $defines = @('-DCJSON_NESTING_LIMIT=16')
    if ($suite.EndsWith('_atom') -and $baseSuite -ne 'sdkconfig') { $defines += '-DCONFIG_TEE_BOARD_ATOMS3_LITE=1' }
    if ($baseSuite -eq 'sdkconfig') { $fixture = if ($suite.EndsWith('_atom')) { 'atom' } else { 'n16' }; $expectAtom = if ($suite.EndsWith('_atom')) { 1 } else { 0 }; $defines += @('-DESP_PLATFORM', "-DEXPECT_ATOM=$expectAtom", '-I', "tests/fixtures/sdkconfig-$fixture") }
    $inputFiles = @('main/ems_core.c','main/shelly_phase.c',(Join-Path $jsonDir 'cJSON.c'))
    if ($suite -in @('shell_http_control','shell_http_runtime','six_kw_brake')) {
        & 'C:/esp-tools/python_env/idf5.3_py3.12_env/Scripts/python.exe' tools/extract_shell_http_uart_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'six_kw_brake') { $defines += @('-I', '.cache') }
    if ($suite -eq 'control_revision') {
        & 'C:/esp-tools/python_env/idf5.3_py3.12_env/Scripts/python.exe' tools/extract_control_revision_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'energy_persistence') {
        & 'C:/esp-tools/python_env/idf5.3_py3.12_env/Scripts/python.exe' tools/extract_energy_persistence_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'appearance') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_appearance_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        $inputFiles = @((Join-Path $jsonDir 'cJSON.c'))
    }
    if ($baseSuite -eq 'support') { $inputFiles = @('main/diagnostic_store.c','main/firmware_check.c') }
    if ($suite -in @('vehicle_plan_http','vehicle_runtime','vehicles','features','plan_http','soc_goal')) { $inputFiles += @('main/ems_features.c') }
    if ($baseSuite -eq 'sdkconfig') { $inputFiles += 'main/firmware_check.c' }
    if ($suite -eq 'diagnostic_http') { $inputFiles += @('main/ems_features.c','main/diagnostic_store.c') }
    if ($suite -eq 'session_storage') { $inputFiles += 'main/charge_sessions.c' }
    if ($suite -eq 'daily_storage') { $inputFiles += 'main/charge_counter.c' }
    if ($suite -eq 'charge_curve') { $inputFiles += 'main/charge_curve.c' }
    if ($suite -eq 'charge_counter') { $inputFiles += @('main/charge_counter.c','main/charge_sessions.c') }
    if ($suite -eq 'vehicle_storage') { $inputFiles += 'main/vehicle_profiles.c' }
    if ($suite -in @('sungrow','sungrow_network')) { $inputFiles += @('main/sungrow_modbus.c') }
    if ($suite -in @('huawei','huawei_reader')) { $inputFiles += @('main/huawei_modbus.c') }
    if ($suite -in @('em24','wallbox_modbus_session')) { $inputFiles += @('main/em24_modbus.c') }
    if ($suite -in @('em24','wallbox_network')) { $inputFiles += @('main/shelly_modbus.c') }
    if ($suite -eq 'opendtu') { $inputFiles += @('main/opendtu_mqtt.c') }
    if ($suite -eq 'mqtt_input') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_mqtt_input_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        $inputFiles += @('main/opendtu_mqtt.c')
    }
    if ($suite -eq 'vehicle_config_http') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' -c "from pathlib import Path; s=Path('main/vehicle_http.inc').read_text(); Path('tests/vehicle_config_http_actual.inc').write_text(s[s.index('static esp_err_t vehicles_post('):s.index('static int vehicle_photo_slot(')])"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'vehicle_plan_http') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' -c "from pathlib import Path; s=Path('main/vehicle_http.inc').read_text(); Path('tests/vehicle_plan_http_actual.inc').write_text(Path('main/plan_http.inc').read_text().split('static esp_err_t plan_handler(')[0]+s[s.index('static esp_err_t vehicle_plan_post('):])"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'assets') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' -X utf8 tools/extract_asset_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'config_apply') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_config_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'gpio_relay') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_gpio_relay_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'phase_controller') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_phase_control_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        $inputFiles += @('main/evcc_bridge.c')
    }
    if ($suite -in @('status_profile','phase_setup')) {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_status_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'status_profile') {
        $inputFiles += @('main/ems_features.c','main/evcc_bridge.c')
    }
    if ($suite -eq 'storage_reset') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_storage_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        $inputFiles += @('main/charge_sessions.c')
    }
    if ($suite -eq 'phase_mqtt_storage') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' tools/extract_phase_auth_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($suite -eq 'shelly_phase') {
        & 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' -X utf8 tools/extract_phase_observed_test.py
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    if ($baseSuite -eq 'github_release') { $inputFiles = @('main/github_release.c',(Join-Path $jsonDir 'cJSON.c')) }
    if ($suite -eq 'terms' -or $suite -eq 'plan_http' -or $suite -eq 'phase_mqtt_storage') { $inputFiles += @((Join-Path $jsonDir 'cJSON.c')) }
    if ($suite -eq 'evcc') { $inputFiles = @('main/evcc_bridge.c',(Join-Path $jsonDir 'cJSON.c')) }
    if ($suite -in @('shell_http_trial_api','control_revision')) { $inputFiles += @('main/evcc_bridge.c','main/vehicle_profiles.c') }
    if ($suite -in @('vehicle_config_http','vehicle_plan_http','vehicle_runtime','vehicles','evcc','phase_controller','status_profile')) { $inputFiles += 'main/vehicle_profiles.c' }
    if ($suite -in @('session_snapshot','history_memory')) { $inputFiles += @('main/charge_sessions.c') }
    if ($suite -eq 'sessions') { $inputFiles = @('main/charge_sessions.c') }
    if ($suite -eq 'phase_voltage') { $inputFiles += 'main/shelly_modbus.c' }
    if ($suite -eq 'review') { $inputFiles += @('main/meter_json.c','main/shelly_modbus.c',(Join-Path $jsonDir 'cJSON.c')) }
    $inputFiles = @($inputFiles | Select-Object -Unique)
    $testFile = if ($suite -eq 'hardware_atom') { 'tests/test_hardware_atom.c' } else { "tests/test_$baseSuite.c" }
    $inputFiles += @("main/expert_params.c")
    $optimization = if ($suite -eq 'http_encoding') { @('-O1', '-UNDEBUG') } else { @() }
    & $compiler cc -target wasm32-wasi @optimization -std=c17 -Wall -Wextra -Werror @defines -I main -I $jsonDir @inputFiles $testFile -o "tests/test_$suite.wasm"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    if ($suite -eq 'energy_profiles') {
        node tools/run_wasi_test.cjs "tests/test_$suite.wasm" > tests/energy-profiles.csv
        $profileResult = $LASTEXITCODE
        Get-Content tests/energy-profiles.csv -Tail 1
        if ($profileResult -ne 0) { exit $profileResult }
    } else {
        node tools/run_wasi_test.cjs "tests/test_$suite.wasm"
    }
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if ($Only.Count -gt 0) { return }
node --test tests/energy.test.cjs tests/appearance-notice.test.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_evcc_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_vehicle_status.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_support_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node --check main/dashboard.js
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_control_status.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_phase_simple_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_charge_button.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node --check main/features.js
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_web_poll.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_status_poll.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_status_profile_demo.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_settings_state.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_pin_reload.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_battery_bridge.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_energy_bridge.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_current_bridge.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_car_bridge.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_demo_grid_fallback.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_power_slider.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_em24_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_review_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_demo_sessions.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_settings_notice.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_demo_restart.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_expert_demo_restart.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_expert_edit_lock.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_expert_curve.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_expert_precision_markers.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_phase_sources_demo.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_phase_mqtt_demo.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_shelly_phase_demo.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_shelly_phase_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_gpio_demo.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_phase_test_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_phase_settings_layout.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_update_notice.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

node tests/test_phase_config_draft.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_diagnostics_memory.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_charge_mode_preference.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_version_dialog.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
node tests/test_telemetry_ui.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if (-not $env:TEENET_TEST_PYTHON) { $env:TEENET_TEST_PYTHON = 'C:\esp-tools\python_env\idf5.3_py3.12_env\Scripts\python.exe' }
node tests/test_backup_zip.cjs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

