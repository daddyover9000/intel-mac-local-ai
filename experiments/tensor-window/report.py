"""Validate a complete sweep from stdin and summarize paired warm rounds."""
import sys,json,statistics
rows=[json.loads(line) for line in sys.stdin]
def check(ok):
    if not ok: raise ValueError('invalid or incomplete comparison')
check(len(rows)==11 and len({r['sha256'] for r in rows})==1)
check([r['mode'] for r in rows]==['pread','direct']+['window']*9)
check([r['slots'] for r in rows[2:]]==[1,2,4,2,4,1,4,1,2])
check(len({r['logical_bytes'] for r in rows})==1)
print('sampled peak working %, min free %, max swap growth bytes',max(r['ram_peak_sample'] for r in rows),min(r['pressure_min'] for r in rows),max(r['swap_growth'] for r in rows))
for s in [1,2,4]:
    a=[r for r in rows[2:] if r['slots']==s]
    check(all(r['disk_read']==r['disk_write']==0 for r in a))
    print(s,{k:round(statistics.median(r[k] for r in a),5) for k in ('seconds','logical_MiBs','source_ns','drain_ns')},'maximum RSS, delta',max(r['peak_rss'] for r in a),max(r['peak_rss_delta'] for r in a))
