// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRY_NAV_PCM_PERIOD_RESAMPLER_H
#define ENTRY_NAV_PCM_PERIOD_RESAMPLER_H

#include <stdint.h>

struct pcm_period_resampler;

/* Link one implementation into the queue. These functions are producer-only.
 * All counts are sample frames. A zero input count queries or performs the
 * terminal flush. The bound is nonmutating and covers a complete call.
 */
struct pcm_period_resampler *pcm_period_resampler_create(unsigned rate, unsigned channels);
void pcm_period_resampler_destroy(struct pcm_period_resampler *state);
int pcm_period_resampler_bound(struct pcm_period_resampler *state, unsigned frames);
int pcm_period_resampler_process(struct pcm_period_resampler *state, const int16_t *samples, unsigned frames,
                                 float *output, unsigned capacity);

#endif
