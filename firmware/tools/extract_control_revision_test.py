"""Keep the test on the actual control mutation and revision-check implementation."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / 'main/app.c').read_text(encoding='utf-8')
start = source.index('static void prepare_manual_setpoint(')
end = source.index('\nstatic bool mqtt_input(', start)
shell = (root / 'main/shell_limits.inc').read_text(encoding='utf-8')
plug = shell[shell.index('static void plug_autostart_on_sample_locked('):shell.index('static void shell_limits_task(')]
(root / 'tests/control_revision_actual.inc').write_text(source[start:end] + '\n' + plug, encoding='utf-8')
