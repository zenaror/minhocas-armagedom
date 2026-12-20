from pathlib import Path
import statistics,sys

def read(path):
    rows=[]
    for line in path.read_text(errors='replace').splitlines():
        d=dict(w.split('=',1) for w in line.split() if '=' in w)
        if not {'frames','window_us'} <= d.keys():continue
        try:
            row={k:int(d.get(k,'-1')) for k in ('frames','window_us','p8_frames','gxm_queue','arm_mhz','errors','interval_max_us')}
            if row['frames']<0 or row['window_us']<=0:continue
            row['fps']=row['frames']*1e6/row['window_us']
            rows.append(row)
        except ValueError:continue
    return rows

def cut(rows):
    starts=[i for i,r in enumerate(rows[:40]) if r['fps']<5]
    if not starts:raise ValueError('no loading boundary')
    start=starts[-1]+1
    ends=[i for i,r in enumerate(rows) if i>100 and i+7<len(rows) and r['fps']<15
          and 27<=statistics.median(r['fps'] for r in rows[i+1:i+8])<=31]
    if not ends:raise ValueError('no natural ending boundary')
    end=ends[0]
    if end<=start:raise ValueError('invalid boundaries')
    result=rows[start:end]
    if any(r['arm_mhz']!=333 or r['gxm_queue']!=1 or r['p8_frames']!=r['frames']
           or r['errors'] for r in result):raise ValueError('clock/P8/queue/error gate failed')
    return result

total=below=frames=0;accepted=0
for name in sys.argv[1:]:
    path=Path(name)
    try: rows=cut(read(path))
    except ValueError as e:
        print(path.parent.name,'excluded:',e)
        continue
    duration=sum(r['window_us'] for r in rows)
    debt=sum(r['window_us'] for r in rows if r['fps']<30)
    n=sum(r['frames'] for r in rows)
    print(f'{path.parent.name}: {100*(duration-debt)/duration:.6f}% {duration/1e6:.3f}s {debt/1e6:.3f}s below, {n*1e6/duration:.3f} FPS, max interval {max(r["interval_max_us"] for r in rows)/1000:.3f} ms')
    total+=duration;below+=debt;frames+=n;accepted+=1
if total:
    print(f'{accepted} complete sessions, {total/1e6:.3f}s, {below/1e6:.3f}s below 30, {100*(total-below)/total:.6f}%, mean {frames*1e6/total:.3f} FPS')
else:
    raise SystemExit(1)
