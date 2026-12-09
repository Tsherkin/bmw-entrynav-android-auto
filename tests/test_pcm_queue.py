# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify offline PCM resampling and transfer into 512-frame planar callbacks."""

import ctypes
import hashlib
import itertools
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import threading
import time


ROOT = Path(__file__).resolve().parents[1]
LAB = ROOT / "src"
OUT_RATE = 44100
PERIOD = 512
CAPACITY = 2048
OK, FULL, INVALID = range(3)
FLOATS = ctypes.POINTER(ctypes.c_float)


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def bind(path):
    lib = ctypes.CDLL(str(path))
    signatures = (
        ('create', ctypes.c_void_p, (ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)),
        ('destroy', None, (ctypes.c_void_p,)),
        ('push', ctypes.c_int, (ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t)),
        ('finish', ctypes.c_int, (ctypes.c_void_p,)),
        ('read', ctypes.c_uint, (ctypes.c_void_p, FLOATS, FLOATS, ctypes.c_uint)),
    )
    for name, result, args in signatures:
        function = getattr(lib, f'pcm_period_{name}')
        function.restype = result
        function.argtypes = args
    return lib


def pull(lib, queue, channels):
    left = (ctypes.c_float * PERIOD)(*([9] * PERIOD))
    right = (ctypes.c_float * PERIOD)(*([9] * PERIOD)) if channels == 2 else None
    read = lib.pcm_period_read(queue, left, right, PERIOD)
    check(read <= PERIOD and all(sample == 0 for sample in left[read:]), 'Left period did not zero-fill')
    if right is not None:
        check(all(sample == 0 for sample in right[read:]), 'Right period did not zero-fill')
        samples = list(itertools.chain.from_iterable(zip(left[:read], right[:read])))
    else:
        samples = left[:read]
    return read, struct.pack(f'<{len(samples)}f', *samples)


def chunks(data, channels, frames):
    offset = 0
    for nframes in itertools.cycle(frames):
        if offset == len(data):
            return
        end = min(offset + nframes * (2 * channels), len(data))
        yield data[offset:end]
        offset = end


def drive(lib, queue, data, channels, chunk_frames):
    out = bytearray()
    full_count = 0
    periods = []

    def read():
        frames, payload = pull(lib, queue, channels)
        periods.append(frames)
        out.extend(payload)
        return frames != 0

    check(not read(), 'A fresh queue must return a silent period')
    for index, packet in enumerate(chunks(data, channels, chunk_frames)):
        while (result := lib.pcm_period_push(queue, packet, len(packet))) == FULL:
            full_count += 1
            check(read(), 'Full queue did not yield any samples')
        check(result == OK, 'Queue rejected a valid packet')
        if index % 5 == 2:
            read()
    while (result := lib.pcm_period_finish(queue)) == FULL:
        full_count += 1
        check(read(), 'Queue could not flush after a read')
    check(result == OK and lib.pcm_period_finish(queue) == OK, 'Final flush must be idempotent')
    check(lib.pcm_period_push(queue, data[:4], 2 * channels) == INVALID, 'Finished queue accepted input')
    while read():
        pass
    check(full_count and any(0 < n < PERIOD for n in periods), 'Run missed backpressure or partial periods')
    return bytes(out), {'retried_packets_or_flushes': full_count, 'period_calls': len(periods),
                        'short_periods': sum(n < PERIOD for n in periods)}


def run_fixture(lib, work, label, data, rate, channels, chunk_frames):
    fifo = lib.pcm_period_create(rate, channels, CAPACITY)
    check(fifo, 'Could not create PCM queue')
    try:
        invalid = ((None, 4), (b'', 0), (b'\1', 1), (b'\0' * 65538, 65538))
        for packet, size in invalid:
            check(lib.pcm_period_push(fifo, packet, size) == INVALID, 'Invalid PCM packet accepted')
        # A legal packet may exceed the size of this queue. It must not be retried forever.
        oversize = b'\0' * (64 * 1024)
        check(lib.pcm_period_push(fifo, oversize, len(oversize)) == INVALID, 'Permanently oversized packet was admitted')
        actual, statistics = drive(lib, fifo, data, channels, chunk_frames)
    finally:
        lib.pcm_period_destroy(fifo)

    pcm, output, reference = (work / f'{label}-{suffix}' for suffix in ('input.pcm', 'queue.f32', 'ffmpeg.f32'))
    pcm.write_bytes(data)
    output.write_bytes(actual)
    command = ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-f', 's16le', '-ar', str(rate),
               '-ac', str(channels), '-i', str(pcm), '-ar', str(OUT_RATE),
               '-c:a', 'pcm_f32le', '-f', 'f32le', str(reference)]
    subprocess.run(command, check=True, timeout=30)
    check(actual == reference.read_bytes(), f'{label} differs from FFmpeg reference')
    check(len(actual) == OUT_RATE * channels * 4, f'{label} did not preserve one second of samples')
    return actual, {'label': label, 'input_rate': rate, 'channels': channels, 'bytes': len(actual),
                    'sha256': digest(output), 'reference_sha256': digest(reference),
                    'command': command, **statistics}


def drive_threads(lib, stereo):
    fifo = lib.pcm_period_create(48000, 2, CAPACITY)
    check(fifo, 'Could not create concurrent PCM queue')
    deadline = time.monotonic() + 10
    finished = threading.Event()
    errors = []
    actual = bytearray()

    def write():
        def retry(operation):
            while (result := operation()) == FULL:
                check(time.monotonic() < deadline, 'Producer timed out during backpressure')
                time.sleep(0.0002)
            check(result == OK, 'Concurrent producer could not write')

        try:
            for packet in chunks(stereo, 2, (97, 881, 163, 31, 257)):
                retry(lambda: lib.pcm_period_push(fifo, packet, len(packet)))
            retry(lambda: lib.pcm_period_finish(fifo))
        except Exception as error:
            errors.append(error)
        finally:
            finished.set()

    producer = threading.Thread(target=write)
    producer.start()
    try:
        while not finished.is_set():
            check(time.monotonic() < deadline, 'Consumer timed out waiting for producer')
            _, samples = pull(lib, fifo, 2)
            actual.extend(samples)
            time.sleep(0.0001)
        while True:
            count, samples = pull(lib, fifo, 2)
            if not count:
                break
            actual.extend(samples)
        if errors:
            raise errors[0]
    finally:
        producer.join()
        lib.pcm_period_destroy(fifo)
    return bytes(actual)


def main():
    # One second of independently generated stereo PCM; no capture or hardware input.
    samples = [round(9000 * math.sin(2 * math.pi * hz * n / 48000))
               for n in range(48000) for hz in (440, 660)]
    stereo = struct.pack('<96000h', *samples)
    folder = ROOT / 'build/pcm-period'
    folder.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='validation-', dir=folder))
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'libswresample', 'libavutil'],
                                    text=True, timeout=10).split()
    library = work / 'pcm-period-queue.so'
    command = ['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic', '-fPIC', '-shared',
               str(LAB/'pcm_period_queue.c'), str(LAB/'pcm_period_resampler_swr.c'), '-o', str(library), *flags]
    subprocess.run(command, check=True, timeout=60)
    lib = bind(library)
    for settings in ((44100, 2, CAPACITY), (16000, 2, CAPACITY), (48000, 2, 31), (48000, 2, 900)):
        check(not lib.pcm_period_create(*settings), f'Invalid queue settings: {settings}')

    actual, media = run_fixture(lib, work, 'synthetic-media', stereo, 48000, 2, (17, 379, 901, 121, 1420))
    checks = [media]
    for lane, hz in (('synthetic-speech', 370), ('synthetic-system', 810)):
        samples = [round(9000 * math.sin(2 * math.pi * hz * n / 16000)) for n in range(16000)]
        raw = struct.pack('<16000h', *samples)
        _, record = run_fixture(lib, work, lane, raw, 16000, 1, (11, 80, 190, 303, 450))
        checks.append(record)
    check(checks[1]['sha256'] != checks[2]['sha256'], 'Mono lane outputs must differ')
    check(drive_threads(lib, stereo) == actual, 'Concurrent producer/consumer changed PCM samples')

    result = {'scope': 'Synthetic 44.1 kHz audio callback. No JACK daemon, audio device or vehicle connection.',
              'synthetic_pcm_sha256': hashlib.sha256(stereo).hexdigest(),
              'output_rate': OUT_RATE, 'period_frames': PERIOD, 'queue_capacity': CAPACITY, 'checks': checks,
              'concurrent_producer_consumer': 'bit-exact', 'invalid_size_and_lifecycle_controls': 'passed',
              'build_command': command, 'work_directory': str(work.relative_to(ROOT)),
              'source_sha256': {name: digest(LAB/name) for name in ('pcm_period_queue.c', 'pcm_period_queue.h',
                                'pcm_period_resampler.h', 'pcm_period_resampler_swr.c')},
              'limits': ['The driver is a host test, without a JACK callback or measured deadlines.',
                         'No clock drift compensation or activation of native audio routes.',
                         'All audio is generated; no phone interoperability is tested.']}
    destination = work/'report.json'
    destination.write_text(json.dumps(result, indent=2) + '\n')
    print(f'3 bit-exact PCM checks, with bounded backpressure, silence and a threaded replay. {destination}')


if __name__ == '__main__':
    main()
