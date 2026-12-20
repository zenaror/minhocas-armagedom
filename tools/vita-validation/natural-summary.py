from pathlib import Path
import statistics
import sys


BASE_FIELDS = (
    't_us', 'frames', 'window_us', 'p8_frames', 'gxm_queue', 'arm_mhz',
    'errors', 'interval_max_us', 'trace_match', 'gpu_queue_failures',
)
ROUND_FIELDS = (
    'round_generation', 'round_begin_us', 'round_end_us', 'round_natural',
    'active_window_us', 'active_frames', 'active_p8_frames', 'active_queued_frames',
    'active_peak_us', 'active_over100',
    'active_paused_frames', 'round_tail_us',
)


def read(path):
    rows = []
    for line in path.read_text(errors='replace').splitlines():
        fields = dict(word.split('=', 1) for word in line.split() if '=' in word)
        if not {'frames', 'window_us'} <= fields.keys():
            continue
        row = {key: int(fields.get(key, '-1')) for key in BASE_FIELDS + ROUND_FIELDS}
        if row['frames'] < 0 or row['window_us'] <= 0:
            raise ValueError('invalid frame window')
        row['fps'] = row['frames'] * 1e6 / row['window_us']
        rows.append(row)
    return rows


def validate_video(row, frames):
    if (row['arm_mhz'] != 333 or row['gxm_queue'] != 1 or row['errors'] != 0
            or row['gpu_queue_failures'] not in (0, -1) or row['p8_frames'] < frames):
        raise ValueError('clock/P8/queue/error gate failed')


def exact_round(rows, natural_menu):
    if not natural_menu:
        raise ValueError('natural end screenshot missing')
    if any(row['round_generation'] not in (0, 1) for row in rows):
        raise ValueError('missing markers or multiple rounds in one capture')
    final = rows[-1]
    begin, end = final['round_begin_us'], final['round_end_us']
    if not (final['round_generation'] == 1 and final['round_natural'] == 1 and 0 < begin < end):
        raise ValueError('natural round boundaries missing')
    if any(row['round_begin_us'] not in (0, begin) or row['round_end_us'] not in (0, end)
           for row in rows):
        raise ValueError('inconsistent round markers')
    if any(current['t_us'] - current['window_us'] != previous['t_us']
           for previous, current in zip(rows, rows[1:])):
        raise ValueError('noncontiguous video windows')
    active = []
    for row in rows:
        duration = row['active_window_us']
        frame_count = row['active_frames']
        overlap = max(0, min(end, row['t_us']) - max(begin, row['t_us'] - row['window_us']))
        if duration != overlap or not 0 <= frame_count <= row['frames'] + 1:
            raise ValueError('round window reconciliation failed')
        if duration == 0:
            if frame_count:
                raise ValueError('confirmation outside round')
            continue
        if row['active_paused_frames'] != 0 or row['active_peak_us'] < 0 or row['active_over100'] < 0:
            raise ValueError('paused or invalid round window')
        validate_video(row, 0)
        if row['round_generation'] != 1 or row['gpu_queue_failures'] != 0:
            raise ValueError('incomplete active marker or queue failure')
        if row['active_p8_frames'] != frame_count or row['active_queued_frames'] != frame_count:
            raise ValueError('active confirmation outside queued P8 route')
        active.append((duration, frame_count, row['active_peak_us'], row['active_over100']))
    if not active or sum(row[0] for row in active) != end - begin:
        raise ValueError('whole-round duration not covered')
    tail = final['round_tail_us']
    if not 0 <= tail <= end - begin:
        raise ValueError('invalid final tail')
    return active, tail, sum(row['active_queued_frames'] for row in rows)


def legacy_round(rows, natural_menu):
    starts = [i for i, row in enumerate(rows[:40]) if row['fps'] < 5]
    if not starts:
        raise ValueError('no loading boundary')
    start = starts[-1] + 1
    # Prefer the verified natural menu suffix, including endings whose mixed
    # terminal window was above 15 FPS. The old fallback preserves comparisons
    # with historical logs lacking a screenshot or trace_match.
    terminal = None
    if natural_menu:
        non_menu = [i for i, row in enumerate(rows) if row['trace_match'] > 0]
        if non_menu:
            last = non_menu[-1]
            menu = rows[last + 1:]
            if (len(menu) >= 7 and all(row['trace_match'] == 0 and row['p8_frames'] == 0 for row in menu)
                    and 27 <= statistics.median(row['fps'] for row in menu[:7]) <= 31):
                terminal = last if rows[last]['p8_frames'] != rows[last]['frames'] else last + 1
        if terminal is None and any(row['trace_match'] >= 0 for row in rows):
            raise ValueError('terminal menu incomplete')
    if terminal is None:
        ends = [i for i, row in enumerate(rows) if i > 100 and i + 7 < len(rows) and row['fps'] < 15
                and 27 <= statistics.median(r['fps'] for r in rows[i + 1:i + 8]) <= 31]
        if not ends:
            raise ValueError('no natural ending boundary')
        terminal = ends[0]
    if terminal <= start:
        raise ValueError('invalid boundaries')
    selected = rows[start:terminal]
    for row in selected:
        validate_video(row, row['frames'])
        if row['p8_frames'] != row['frames']:
            raise ValueError('P8 frame count mismatch')
    active = [(row['window_us'], row['frames'], row['interval_max_us'], 0) for row in selected]
    mixed_us = 0
    if terminal < len(rows) and rows[terminal]['trace_match'] > 0:
        mixed_us = rows[terminal]['window_us']
    return active, mixed_us


def summarize(active):
    duration = sum(row[0] for row in active)
    below = sum(us for us, frames, _, _ in active if frames * 1_000_000 < 30 * us)
    frames = sum(row[1] for row in active)
    return duration, below, frames, max(row[2] for row in active), sum(row[3] for row in active)


def main(paths):
    totals = {'marked': [], 'legacy': []}
    for name in paths:
        path = Path(name)
        try:
            rows = read(path)
            if not rows:
                raise ValueError('no complete video rows')
            natural_menu = (path.parent / 'natural-end.png').is_file()
            marked = any(row['round_generation'] >= 0 for row in rows)
            if marked:
                active, boundary, queued = exact_round(rows, natural_menu)
            else:
                active, boundary = legacy_round(rows, natural_menu)
            duration, below, frames, peak, over100 = summarize(active)
        except (ValueError, OSError) as error:
            print(path.parent.name, 'excluded:', error)
            continue
        kind = 'marked' if marked else 'legacy'
        print(f'{path.parent.name} ({kind}): {100*(duration-below)/duration:.6f}% '
              f'{duration/1e6:.3f}s {below/1e6:.3f}s below, {frames*1e6/duration:.3f} FPS, '
              f'max interval {peak/1000:.3f} ms')
        if marked:
            print(f'  {over100} intervals >100 ms, final unpresented tail {boundary/1000:.3f} ms, '
                  f'{queued}/{frames} queued confirmations')
        elif boundary:
            lower = 100 * (duration - below) / (duration + boundary)
            print(f'  terminal mixed window {boundary/1e6:.3f}s; pessimistic bound {lower:.6f}%')
        totals[kind].append((duration, below, frames, boundary))
    for kind, group in totals.items():
        if group:
            duration, below, frames, boundary = map(sum, zip(*group))
            print(f'{len(group)} complete {kind} sessions, {duration/1e6:.3f}s, '
                  f'{below/1e6:.3f}s below 30, {100*(duration-below)/duration:.6f}%, '
                  f'mean {frames*1e6/duration:.3f} FPS')
            if kind == 'legacy' and boundary:
                print(f'  mixed terminal windows {boundary/1e6:.3f}s; pessimistic bound '
                      f'{100*(duration-below)/(duration+boundary):.6f}%')
    return 0 if any(totals.values()) else 1


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))
