// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRY_NAV_PCM_PERIOD_QUEUE_H
#define ENTRY_NAV_PCM_PERIOD_QUEUE_H

#include <stddef.h>
#include <stdint.h>

struct pcm_period_queue;

enum pcm_period_result {
    PCM_PERIOD_OK,
    PCM_PERIOD_FULL,
    PCM_PERIOD_INVALID,
    PCM_PERIOD_FAILED
};

enum { PCM_PERIOD_RATE = 44100, PCM_PERIOD_MAX_PACKET = 64 * 1024 };

// One producer and one consumer per queue. Create and destroy while both are stopped.
// Capacity is a power of two from 128 to 131072 in 44.1 kHz output frames. The lab profiles are
// 48 kHz stereo and 16 kHz mono, both with signed little-endian 16-bit inputs.
struct pcm_period_queue *pcm_period_create(unsigned rate, unsigned channels, unsigned capacity);
void pcm_period_destroy(struct pcm_period_queue *queue);

// Producer only. A full queue refuses the whole packet without changing resampler state.
enum pcm_period_result pcm_period_push(struct pcm_period_queue *queue, const uint8_t *bytes, size_t size);
enum pcm_period_result pcm_period_finish(struct pcm_period_queue *queue);

// Consumer only. Output planes are separate, caller-owned arrays for the entire period.
// Pass no right plane for mono. This operation fills a shortage with silence and
// returns the number of queued frames copied. It does no allocation or I/O.
unsigned pcm_period_read(struct pcm_period_queue *queue, float *left, float *right, unsigned frames);

#endif
