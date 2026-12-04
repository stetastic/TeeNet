"""Exercise the actual private HTTP/normal smoothing selection in UART replies."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / 'main/app.c').read_text(encoding='utf-8')
start = source.index('        control_report(&settings,actual_a,request,house_power_w,house_ok,currents);')
end = source.index('        bool holding=wallbox_meter_hold_locked(report_now);', start)
(root / 'tests/shell_http_uart_actual.inc').write_text(source[start:end], encoding='utf-8')
start=source.index('                    /* PRIVATE_HTTP_CURRENT_SENT_BEGIN */')
end=source.index('                    /* PRIVATE_HTTP_CURRENT_SENT_END */',start)
(root/'tests/shell_http_uart_sent_actual.inc').write_text(source[start:end],encoding='utf-8')

# Exercise the Shelly correction at the point where it edits a real UART reply.
# Hold, grid protection and network fallback must still get the final say.
start = source.index('        float six_delta=', source.index('if(!private_smoothed)manual_report_smooth('))
end = source.index('        meter_hold_report(', start)
grid_guard = source.index('grid_guard_report_locked(', end)
fallback = source.index('wired_backup_report(', grid_guard)
source.index('size_t len=shell_meter_reply_locked(', fallback)
generated = root / '.cache/six_kw_uart_actual.inc'
generated.parent.mkdir(exist_ok=True)
generated.write_text(source[start:end], encoding='utf-8')
