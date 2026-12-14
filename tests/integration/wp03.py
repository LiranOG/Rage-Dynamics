"""Full mock CLI, no successful DirectInput invocation."""
import datetime
import json
from pathlib import Path
import subprocess
import sys
import tempfile

if not __debug__:
    raise RuntimeError("assertions required")

def run(*args, code=0):
    cmd = [sys.argv[1], "--mock", *map(str, args)]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
    print(datetime.datetime.now().astimezone().isoformat(), subprocess.list2cmdline(cmd), p.returncode, p.stderr)
    assert p.returncode == code
    return [json.loads(line) for line in p.stdout.splitlines()]

for rate in [0, 251, 999, 1001]:
    run("--hz",rate,code=2)
run("--timer","highres",code=2)
run("--debounce-ms","101",code=2)
rows = run()
edges = [e for row in rows[1:-2] for e in row['events']]
assert [e['seq'] for e in edges] == list(range(1,9))
assert [e['value'] for e in edges] == [True,False,True,False,True,False,9000,4294967295]
assert rows[1]['event_baseline'] and not rows[1]['events']
assert all(e['ts_ns']==r['ts_ns'] for r in rows[1:-2] for e in r['events'])
filtered = run('--debounce-ms',10)
assert [e for e in edges if e['kind']!='button'] == [
    dict(e,seq=e['seq']+2) for r in filtered[1:-2] for e in r['events']]
assert [r['axes'] for r in filtered[1:-2]] == [r['axes'] for r in rows[1:-2]]
for hz in [250,500,1000]:
    for timer in ['sleep','highres']:
        data = run("--hz",hz,"--timer",timer,"--ms",65,"--still")
        s = data[-1]
        attempts = data[1:-2]
        assert s['requested_hz']==hz and s['timer']==timer and s['usb_rate_hz'] is None
        assert s['duplicates']==len(attempts)-1 and s['changes']==0 and s['failed_reads']==0
        assert len(attempts)+s['skipped_slots']+s['unpolled_tail']==(65*hz+999)//1000
        assert s['skipped_slots']==sum(r['skipped_slots'] for r in attempts)
        assert s['missed_deadlines']==sum(r['deadline_miss'] for r in attempts)
        assert all(r['read_begin_ns']<=r['ts_ns']<=r['read_begin_ns']+r['read_ns'] for r in attempts)
        assert s['achieved_hz']==len(attempts)*1e9/s['elapsed_ns']
        for a,b in zip(attempts,attempts[1:]):
            assert a['deadline_ns']==b['target_ns']
            assert b['host_start_ns'] - b['target_ns']==b['late_ns']
fault = run('--hz',250,'--disconnect',code=3)
assert fault[-1]['termination']=='disconnect' and fault[-1]['unpolled_tail']>0
assert 'events' not in fault[-3] and fault[-3]['primary']['code']=='disconnected'
with tempfile.TemporaryDirectory(dir=".") as folder:
    src = Path(folder)/"v1.rdp1"
    dst = Path(folder)/"v2.rdp2"
    run("--calibrate","--profile",src)
    before = src.read_bytes()
    run("--migrate-to",dst,"--profile",src)
    assert src.read_bytes()==before and "2 validated migrated-v1" in dst.read_text()
    run("--migrate-to",dst,"--profile",src,code=2)
    migrated = run("--profile",dst)
    assert [r['input'] for r in migrated[1:-2]]==[r['input'] for r in rows[1:-2]]
    dst.write_text(dst.read_text().replace("quality","junk"))
    run("--profile",dst,code=2)
print("WP03 CLI checks passed")
