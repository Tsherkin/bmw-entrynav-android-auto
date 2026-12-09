# Existing offline media prototypes

This is a reviewed subset of the project's pre-existing offline lab, developed before this public repository. It is not a native Android Auto receiver or an installation package. The broader private lab contains protocol, ARM emulation and platform research that is not included in this initial release.

| Files | Purpose | Limit |
| --- | --- | --- |
| `i420_pack.*` | Validate and pack CPU-readable I420 planes, including even crops and independent strides | No hardware decoder, buffer import or display ownership |
| `pcm_period_queue.*`, `pcm_period_resampler*` | Bounded single-producer/single-consumer PCM queue and FFmpeg resampling wrapper | No native audio routing, JACK activation or real-time scheduling guarantee |
| `video_presentation_clock.*` | Convert ordered media timestamps to monotonic deadlines and audio frame indices | Timebase and buffering lead are caller assumptions; no phone timing validation |

## Provenance and license

The implementation files and tests originate in the owner's existing `offline-lab` project artifacts. Existing GPL-3.0-or-later notices are retained; that license also applies to the selected previously unmarked project files. No NBT-AAD/TurboCode, firmware, decompilation or third-party implementation source is included here. FFmpeg is an external build/runtime dependency, not vendored source.

Publication changes are limited to adding license identifiers, relocating source/tests, replacing private test-fixture reads with generated data, and directing test output to ignored `build/` directories. The clock's former H.264-header dependency was replaced with the identical standard `INT64_MIN` timestamp sentinel. The I420 C test logic is unchanged. The PCM and clock checks preserve the previous validation logic but are standalone synthetic tests, not reproductions of the private integrated receiver evidence.

## Reproduce the public subset

Requirements: a Linux host with a C11 compiler supporting AddressSanitizer/UndefinedBehaviorSanitizer, Python 3, pkg-config, FFmpeg command-line tools, and FFmpeg development headers/libraries for `libswresample` and `libavutil` (the channel-layout API is required).

From the repository root:

```sh
sh tests/run.sh
```

This runs 12 I420 cases under sanitizers, 18 generated video deadlines and 10 clock controls, and three PCM comparisons against FFmpeg plus backpressure, underflow, lifecycle and threaded replay checks. PCM and clock tests compile normally; only the I420 test uses sanitizers. Media tests write under `build/`. The runner also executes 11 offline HSFZ tests, whose CLI checks use temporary synthetic files. All tests are offline. They neither connect to nor operate a vehicle, phone, audio device or network service.
