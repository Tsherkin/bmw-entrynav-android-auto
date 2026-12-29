// SPDX-License-Identifier: GPL-3.0-or-later
#include "i420_output_pool.h"
#include "i420_pack.h"

#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>

enum { MAX_SLOTS_PER_SIZE = 8 };

struct i420_output_frame {
    struct i420_generation *generation;
    uint8_t *pixels;
    unsigned references;
};

struct i420_generation {
    struct i420_output_pool *owner;
    unsigned width, height, occupied;
    size_t frame_bytes;
    uint8_t *storage;
    struct i420_output_frame slots[];
};

struct i420_output_pool {
    pthread_mutex_t mutex;
    struct i420_generation *active, *retired;
    size_t max_frame_bytes;
    unsigned slot_count;
    bool closed;
};

static struct i420_generation *create_generation(struct i420_output_pool *pool, unsigned width, unsigned height,
                                                  size_t frame_bytes)
{
    struct i420_generation *generation = calloc(1, sizeof(*generation) + pool->slot_count * sizeof(*generation->slots));
    if (!generation) return NULL;
    generation->storage = malloc(frame_bytes * pool->slot_count);
    if (!generation->storage) {
        free(generation);
        return NULL;
    }
    generation->owner = pool;
    generation->width = width;
    generation->height = height;
    generation->frame_bytes = frame_bytes;
    for (unsigned i = 0; i < pool->slot_count; ++i) {
        generation->slots[i].generation = generation;
        generation->slots[i].pixels = generation->storage + i * frame_bytes;
    }
    return generation;
}

static void remove_idle(struct i420_generation **slot)
{
    struct i420_generation *generation = *slot;
    if (!generation || generation->occupied) return;
    *slot = NULL;
    free(generation->storage);
    free(generation);
}

static void free_pool(struct i420_output_pool *pool)
{
    pthread_mutex_destroy(&pool->mutex);
    free(pool);
}

struct i420_output_pool *i420_output_pool_create(unsigned slots_per_size, size_t max_frame_bytes)
{
    if (!slots_per_size || slots_per_size > MAX_SLOTS_PER_SIZE || !max_frame_bytes ||
        max_frame_bytes > SIZE_MAX / slots_per_size) return NULL;
    struct i420_output_pool *pool = calloc(1, sizeof(*pool));
    if (!pool) return NULL;
    if (pthread_mutex_init(&pool->mutex, NULL)) {
        free(pool);
        return NULL;
    }
    pool->slot_count = slots_per_size;
    pool->max_frame_bytes = max_frame_bytes;
    return pool;
}

void i420_output_pool_destroy(struct i420_output_pool *pool)
{
    if (!pool) return;
    pthread_mutex_lock(&pool->mutex);
    pool->closed = true;
    remove_idle(&pool->active);
    remove_idle(&pool->retired);
    const bool empty = !pool->active && !pool->retired;
    pthread_mutex_unlock(&pool->mutex);
    if (empty) free_pool(pool);
}

static enum i420_output_result select_size(struct i420_output_pool *pool, unsigned width, unsigned height,
                                            size_t frame_bytes)
{
    if (pool->active && pool->active->width == width && pool->active->height == height) return I420_OUTPUT_OK;
    if (pool->retired && pool->active && pool->active->occupied) return I420_OUTPUT_FULL;

    /* Drop an idle size before allocating so even a reconfiguration with a
     * pending consumer reference stays within two sets of backing slots. */
    remove_idle(&pool->active);
    struct i420_generation *next = create_generation(pool, width, height, frame_bytes);
    if (!next) return I420_OUTPUT_NO_MEMORY;
    if (pool->active) pool->retired = pool->active;
    pool->active = next;
    return I420_OUTPUT_OK;
}

enum i420_output_result i420_output_pool_acquire(struct i420_output_pool *pool, unsigned width,
                                                unsigned height, struct i420_output_frame **frame)
{
    const size_t bytes = i420_packed_size(width, height);
    if (!pool || !frame || !bytes || bytes > pool->max_frame_bytes) return I420_OUTPUT_INVALID;
    pthread_mutex_lock(&pool->mutex);
    enum i420_output_result result = pool->closed ? I420_OUTPUT_INVALID : select_size(pool, width, height, bytes);
    if (result == I420_OUTPUT_OK) {
        result = I420_OUTPUT_FULL;
        for (unsigned i = 0; i < pool->slot_count; ++i) {
            struct i420_output_frame *slot = &pool->active->slots[i];
            if (!slot->references) {
                slot->references = 1;
                ++pool->active->occupied;
                *frame = slot;
                result = I420_OUTPUT_OK;
                break;
            }
        }
    }
    pthread_mutex_unlock(&pool->mutex);
    return result;
}

unsigned i420_output_pool_generations(struct i420_output_pool *pool)
{
    if (!pool) return 0;
    pthread_mutex_lock(&pool->mutex);
    const unsigned count = (pool->active != NULL) + (pool->retired != NULL);
    pthread_mutex_unlock(&pool->mutex);
    return count;
}

uint8_t *i420_output_frame_pixels(struct i420_output_frame *frame)
{
    return frame->pixels;
}

size_t i420_output_frame_size(const struct i420_output_frame *frame)
{
    return frame->generation->frame_bytes;
}

struct i420_output_frame *i420_output_frame_retain(struct i420_output_frame *frame)
{
    if (!frame) return NULL;
    struct i420_output_pool *pool = frame->generation->owner;
    pthread_mutex_lock(&pool->mutex);
    const bool room = frame->references < UINT_MAX;
    if (room) ++frame->references;
    pthread_mutex_unlock(&pool->mutex);
    return room ? frame : NULL;
}

void i420_output_frame_release(struct i420_output_frame *frame)
{
    if (!frame) return;
    struct i420_generation *generation = frame->generation;
    struct i420_output_pool *pool = generation->owner;
    pthread_mutex_lock(&pool->mutex);
    if (--frame->references == 0) {
        --generation->occupied;
        remove_idle(&pool->retired);
        if (pool->closed) remove_idle(&pool->active);
    }
    const bool empty = pool->closed && !pool->active && !pool->retired;
    pthread_mutex_unlock(&pool->mutex);
    if (empty) free_pool(pool);
}
