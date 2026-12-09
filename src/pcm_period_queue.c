// SPDX-License-Identifier: GPL-3.0-or-later
#include "pcm_period_queue.h"
#include "pcm_period_resampler.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdlib.h>

struct pcm_period_queue {
    struct pcm_period_resampler *resampler;
    int16_t *samples;
    float *converted;
    float *ring;
    unsigned channels;
    unsigned capacity;
    _Atomic uint32_t read_pos;
    _Atomic uint32_t write_pos;
    bool finished;
    bool failed;
};

struct pcm_period_queue *pcm_period_create(unsigned rate, unsigned channels, unsigned capacity)
{
    if (!((channels == 1 && rate == 16000) || (channels == 2 && rate == 48000)) ||
        capacity < 128 || capacity > 131072 || (capacity & (capacity - 1)))
        return NULL;

    struct pcm_period_queue *queue = calloc(1, sizeof(*queue));
    if (!queue)
        return NULL;
    queue->channels = channels;
    queue->capacity = capacity;
    atomic_init(&queue->read_pos, 0);
    atomic_init(&queue->write_pos, 0);
    queue->samples = malloc(PCM_PERIOD_MAX_PACKET / 2 * sizeof(*queue->samples));
    queue->converted = malloc(capacity * channels * sizeof(*queue->converted));
    queue->ring = calloc(capacity * channels, sizeof(*queue->ring));
    queue->resampler = pcm_period_resampler_create(rate, channels);
    if (!queue->samples || !queue->converted || !queue->ring || !queue->resampler ||
        !atomic_is_lock_free(&queue->read_pos) || !atomic_is_lock_free(&queue->write_pos)) {
        pcm_period_destroy(queue);
        return NULL;
    }
    return queue;
}

void pcm_period_destroy(struct pcm_period_queue *queue)
{
    if (!queue)
        return;
    pcm_period_resampler_destroy(queue->resampler);
    free(queue->samples);
    free(queue->converted);
    free(queue->ring);
    free(queue);
}

static enum pcm_period_result convert(struct pcm_period_queue *queue, const uint8_t *bytes, unsigned frames)
{
    if (queue->failed)
        return PCM_PERIOD_FAILED;

    uint32_t first = atomic_load_explicit(&queue->write_pos, memory_order_relaxed);
    uint32_t consumed = atomic_load_explicit(&queue->read_pos, memory_order_acquire);
    unsigned free_frames = queue->capacity - (first - consumed);
    int limit = pcm_period_resampler_bound(queue->resampler, frames);
    if (limit < 0) {
        queue->failed = true;
        return PCM_PERIOD_FAILED;
    }
    if ((unsigned)limit > free_frames)
        return (unsigned)limit > queue->capacity ? PCM_PERIOD_INVALID : PCM_PERIOD_FULL;

    for (unsigned i = 0; i < frames * queue->channels; ++i) {
        int word = bytes[2 * i] | (bytes[2 * i + 1] << 8);
        queue->samples[i] = (int16_t)((word ^ 0x8000) - 0x8000);
    }
    int converted = pcm_period_resampler_process(queue->resampler, queue->samples, frames, queue->converted,
                                                 free_frames);
    if (converted < 0 || (unsigned)converted > free_frames) {
        queue->failed = true;
        return PCM_PERIOD_FAILED;
    }
    for (unsigned i = 0; i < (unsigned)converted; ++i) {
        size_t pos = ((first + i) & (queue->capacity - 1)) * queue->channels;
        for (unsigned ch = 0; ch < queue->channels; ++ch)
            queue->ring[pos + ch] = queue->converted[i * queue->channels + ch];
    }
    atomic_store_explicit(&queue->write_pos, first + (uint32_t)converted, memory_order_release);
    return PCM_PERIOD_OK;
}

enum pcm_period_result pcm_period_push(struct pcm_period_queue *queue, const uint8_t *bytes, size_t size)
{
    if (!queue || !bytes || !size || size > PCM_PERIOD_MAX_PACKET || queue->finished ||
        size % (2 * queue->channels))
        return PCM_PERIOD_INVALID;
    return convert(queue, bytes, (unsigned)(size / (2 * queue->channels)));
}

enum pcm_period_result pcm_period_finish(struct pcm_period_queue *queue)
{
    if (!queue)
        return PCM_PERIOD_INVALID;
    if (queue->finished)
        return PCM_PERIOD_OK;
    enum pcm_period_result result = convert(queue, NULL, 0);
    if (result == PCM_PERIOD_OK)
        queue->finished = true;
    return result;
}

unsigned pcm_period_read(struct pcm_period_queue *queue, float *left, float *right, unsigned frames)
{
    if (!queue || !left || (queue->channels == 2 && (!right || right == left)) ||
        (queue->channels == 1 && right))
        return 0;

    uint32_t first = atomic_load_explicit(&queue->read_pos, memory_order_relaxed);
    uint32_t produced = atomic_load_explicit(&queue->write_pos, memory_order_acquire);
    unsigned ready = produced - first;
    unsigned copied = ready < frames ? ready : frames;
    for (unsigned i = 0; i < copied; ++i) {
        size_t pos = ((first + i) & (queue->capacity - 1)) * queue->channels;
        left[i] = queue->ring[pos];
        if (right)
            right[i] = queue->ring[pos + 1];
    }
    for (unsigned i = copied; i < frames; ++i) {
        left[i] = 0;
        if (right)
            right[i] = 0;
    }
    atomic_store_explicit(&queue->read_pos, first + copied, memory_order_release);
    return copied;
}
