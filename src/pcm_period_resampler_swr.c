// SPDX-License-Identifier: GPL-3.0-or-later
#include "pcm_period_queue.h"
#include "pcm_period_resampler.h"

#include <stdlib.h>

#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>

struct pcm_period_resampler {
    SwrContext *swr;
};

struct pcm_period_resampler *pcm_period_resampler_create(unsigned rate, unsigned channels)
{
    struct pcm_period_resampler *state = calloc(1, sizeof(*state));
    if (!state)
        return NULL;
    AVChannelLayout layout = {0};
    av_channel_layout_default(&layout, (int)channels);
    int status = swr_alloc_set_opts2(&state->swr, &layout, AV_SAMPLE_FMT_FLT, PCM_PERIOD_RATE,
                                     &layout, AV_SAMPLE_FMT_S16, (int)rate, 0, NULL);
    av_channel_layout_uninit(&layout);
    if (status < 0 || swr_init(state->swr) < 0) {
        pcm_period_resampler_destroy(state);
        return NULL;
    }
    return state;
}

void pcm_period_resampler_destroy(struct pcm_period_resampler *state)
{
    if (!state)
        return;
    swr_free(&state->swr);
    free(state);
}

int pcm_period_resampler_bound(struct pcm_period_resampler *state, unsigned frames)
{
    return swr_get_out_samples(state->swr, (int)frames);
}

int pcm_period_resampler_process(struct pcm_period_resampler *state, const int16_t *samples, unsigned frames,
                                 float *output, unsigned capacity)
{
    const uint8_t *input[] = {(const uint8_t *)samples};
    uint8_t *planes[] = {(uint8_t *)output};
    return swr_convert(state->swr, planes, (int)capacity, frames ? input : NULL, (int)frames);
}
