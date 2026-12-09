# SPDX-License-Identifier: GPL-3.0-or-later
"""Test mapping decoded presentation timestamps to a synthetic monotonic clock."""

import ctypes
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
LAB = ROOT / "src"
UINT64_MAX = (1 << 64) - 1
UNKNOWN_PTS = -(1 << 63)
SECOND = 1_000_000_000
OK, MISSING, DISORDER, OVERFLOW, INVALID = range(5)


class Clock(ctypes.Structure):
    _fields_ = [('rate', ctypes.c_uint32), ('lead', ctypes.c_uint64), ('origin_ns', ctypes.c_uint64),
                ('origin_pts', ctypes.c_int64), ('last_pts', ctypes.c_int64), ('anchored', ctypes.c_bool)]


def require(valid, message):
    if not valid:
        raise ValueError(message)


def main():
    # Deterministic decoded-order timestamps; no private receiver capture required.
    rate = 90_000
    pts = [3_000 * i for i in range(18)]
    lead = 2 * SECOND // 30
    start = 63 * SECOND
    workroot = ROOT/'build/video-timing'
    workroot.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='clock-', dir=workroot))
    library = work/'clock.so'
    command = ['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic', '-shared', '-fPIC',
               str(LAB/'video_presentation_clock.c'), '-o', str(library)]
    subprocess.run(command, check=True, timeout=30)
    lib = ctypes.CDLL(str(library))
    init = lib.video_presentation_clock_init
    init.argtypes = (ctypes.POINTER(Clock), ctypes.c_uint32, ctypes.c_uint64)
    init.restype = ctypes.c_bool
    deadline = lib.video_presentation_deadline
    deadline.argtypes = (ctypes.POINTER(Clock), ctypes.c_int64, ctypes.c_uint64,
                         ctypes.POINTER(ctypes.c_uint64))
    deadline.restype = ctypes.c_int
    audio_frame = lib.video_presentation_audio_frame
    audio_frame.argtypes = (ctypes.c_uint64, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint64))
    audio_frame.restype = ctypes.c_bool
    clock = Clock()

    def plan(value, now):
        due = ctypes.c_uint64(42)
        result = deadline(ctypes.byref(clock), value, now, ctypes.byref(due))
        return result, due.value

    require(plan(0, 0) == (INVALID, 42), 'Uninitialized clock returned a deadline')
    require(not init(ctypes.byref(clock), 0, 0) and not init(ctypes.byref(clock), SECOND + 1, 0),
            'Invalid timebase accepted')
    require(init(ctypes.byref(clock), rate, lead), 'Known fixture clock could not be initialized')
    require(plan(UNKNOWN_PTS, start - lead) == (MISSING, 42), 'Unknown PTS changed the origin before anchoring')
    timeline = []
    for i, stamp in enumerate(pts):
        now = start if not i else start + (i * 79_123_456) % SECOND
        expected = start + lead + (stamp - pts[0]) * SECOND // rate
        result, due = plan(stamp, now)
        require(result == OK and due == expected, 'Presentation time drifted with input arrival')
        timeline.append(due)
    require(len(timeline) == 18 and timeline == sorted(set(timeline)), 'Fixture missed ordered presentation deadlines')
    require(plan(pts[-1], UINT64_MAX) == (OK, timeline[-1]), 'Duplicate PTS did not preserve its deadline')
    require(plan(pts[0], start) == (DISORDER, 42), 'An older picture changed the active timeline')
    require(plan(UNKNOWN_PTS, start) == (MISSING, 42), 'Missing PTS should preserve an active timeline')
    seven_hours = pts[0] + 7 * 3600 * rate + 1
    require(plan(seven_hours, 0) == (OK, start + lead + 7 * 3600 * SECOND + SECOND // rate),
            'Long-horizon time lost whole or fractional seconds')

    require(init(ctypes.byref(clock), 1, 20), 'Could not reset after long horizon')
    require(plan(-10, UINT64_MAX - 10) == (OVERFLOW, 42), 'First deadline wrapped around')
    require(plan(-3, 1000) == (OK, 1020), 'Failed anchor contaminated the new stream')
    require(plan((1 << 63) - 1, 1001) == (OVERFLOW, 42), 'Huge tick distance was not rejected')
    require(plan(1, 1001) == (OK, 4 * SECOND + 1020), 'Signed zero crossing or overflow recovery failed')

    require(init(ctypes.byref(clock), SECOND, 0), 'A nanosecond clock is a supported control')
    require(plan(73, UINT64_MAX - 1) == (OK, UINT64_MAX - 1) and
            plan(74, 0) == (OK, UINT64_MAX) and plan(75, 0) == (OVERFLOW, 42),
            'Deadline overflow at one nanosecond beyond the range was missed')

    frame = ctypes.c_uint64(42)
    for elapsed in (0, 1, 9_999_999, 10_000_000, 10_000_001, UINT64_MAX):
        require(audio_frame(elapsed, 44100, ctypes.byref(frame)) and
                frame.value == (elapsed * 44100 + SECOND - 1) // SECOND,
                'Audio alignment rounded a deadline to the wrong sample frame')
    frame.value = 42
    require(not audio_frame(UINT64_MAX, (1 << 32) - 1, ctypes.byref(frame)) and
            not audio_frame(SECOND, 0, ctypes.byref(frame)) and frame.value == 42,
            'Invalid audio sample rate or overflowing deadline changed the output')

    result = {'scope': 'Synthetic monotonic mapping from generated timestamps to video presentation deadlines',
              'fixture_ticks_per_second': rate,
              'lead_ns': lead, 'synthetic_monotonic_origin_ns': start, 'picture_count': len(timeline),
              'deadlines_ns': timeline, 'controls': ['unknown before and after anchor', 'invalid clock rate',
                'duplicate and regressing timestamps', 'long-horizon rounding', 'reset and signed zero crossing',
                'first deadline overflow', 'large timebase offset overflow', 'one-nanosecond overflow',
                'audio frame rounding across callback boundaries', 'invalid and overflowing audio conversion'],
              'command': command, 'work_directory': str(work.relative_to(ROOT)),
              'limits': ['Tick rate and buffering lead come from the synthetic fixture.',
                         'Actual timing, jitter buffer sizing, phone PTS units and synchronization with audio remain unverified.']}
    target = work/'report.json'
    target.write_text(json.dumps(result, indent=2) + '\n')
    print(f'{len(timeline)} picture deadlines and {len(result["controls"])} clock controls passed. {target}')


if __name__ == '__main__':
    main()
