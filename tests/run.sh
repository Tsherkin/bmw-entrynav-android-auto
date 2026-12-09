#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -Isrc src/i420_pack.c tests/i420_pack_lab.c -o build/i420-pack-test
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 build/i420-pack-test test
python3 -B tests/test_video_clock.py
python3 -B tests/test_pcm_queue.py
python3 -B -m unittest discover -s tests -p test_hsfz_summary.py -v
