from pathlib import Path
import statistics, sys

# Keep denominator aligned with the operator's start/end rule.
def records(path):
    output=[]
    for line in path.read_text(errors='replace').splitlines():
        fields=dict(word.split('=',1) for word in line.split() if '=' in word)
        if 'window_us' in fields and 'frames' in fields:
            try:
                fields['fps']=int(fields['frames'])*1e6/int(fields['window_us'])
            except (ValueError,ZeroDivisionError):
                continue
            output.append(fields)
    return output

summaries=[]
for arg in sys.argv[1:]:
    path=Path(arg)
    rows=records(path/'perf-video.log')
    start=[i+1 for i,row in enumerate(rows[:40]) if row['fps']<5]
    end=[i for i,row in enumerate(rows) if i>100 and i+7<len(rows) and row['fps']<15
         and 27<=statistics.median(x['fps'] for x in rows[i+1:i+8])<=31]
    if not(start and end) or end[0]<=start[-1]:
        print(path.name,'incomplete',flush=True)
        continue
    active=rows[start[-1]:end[0]]
    def count(key):return sum(int(row.get(key,0)) for row in active)
    duration=count('window_us'); below=sum(int(row['window_us']) for row in active if row['fps']<30)
    report=[int(row['previous_video_report_us']) for row in active if 'previous_video_report_us' in row]
    peak=max(int(row['interval_max_us']) for row in active)
    assert all(row['gxm_queue']=='1' and row['arm_mhz']=='333' and row['p8_frames']==row['frames'] and row['video_async']=='1' and row['errors']=='0' for row in active),path
    assert count('gpu_queue_failures')==0,path
    audio=[]
    if (path/'perf-audio.log').exists():
        for line in (path/'perf-audio.log').read_text(errors='replace').splitlines():
            row=dict(word.split('=',1) for word in line.split() if '=' in word)
            if 't_us' in row and int(active[0]['t_us'])-int(active[0]['window_us'])<=int(row['t_us'])<=int(active[-1]['t_us']):audio.append(row)
    def audio_count(key):return sum(int(row.get(key,0)) for row in audio)
    print(f'{path.name} gameplay={duration/1e6:.3f}s below={below/1e6:.3f}s gate={100*(1-below/duration):.6f}% mean={count("frames")*1e6/duration:.3f} FPS max={peak/1000:.3f}ms over100={count("over_100ms")} report_p50={statistics.median(report)/1000:.3f}ms report_max={max(report)/1000:.3f}ms audio_gaps={audio_count("gaps")} audio_blocks={audio_count("blocks")} mute={audio_count("mute")} near_clip={audio_count("near_clip")}',flush=True)
    if len(rows)>263:
        row=rows[263]; print(f'  W263: {row["fps"]:.3f} FPS report={int(row["previous_video_report_us"])/1000:.3f}ms active={start[-1]<=263<end[0]}',flush=True)
    for i,row in enumerate(active,start[-1]):
        if row['fps']<30:
            print(f'  W{i} {row["fps"]:.3f} FPS; peak={int(row["interval_max_us"])/1000:.3f}ms coro={int(row.get("coro_wait_us",0))/1000:.3f}ms report={int(row.get("previous_video_report_us",0))/1000:.3f}ms',flush=True)
    summaries.append((duration,below,count('frames'),peak,count('over_100ms')))
if summaries:
    duration,below,frames=map(sum,zip(*(r[:3] for r in summaries)))
    print(f'{len(summaries)} complete games; {duration/1e6:.3f}s; below={below/1e6:.3f}s; {100*(1-below/duration):.6f}%; mean={frames*1e6/duration:.3f} FPS; max={max(r[3] for r in summaries)/1000:.3f}ms; over100={sum(r[4] for r in summaries)}',flush=True)
else:
    raise SystemExit(1)
