// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRY_NAV_I420_OUTPUT_POOL_H
#define ENTRY_NAV_I420_OUTPUT_POOL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct i420_output_pool;
struct i420_output_frame;

enum i420_output_result {
    I420_OUTPUT_OK,
    I420_OUTPUT_FULL,
    I420_OUTPUT_INVALID,
    I420_OUTPUT_NO_MEMORY,
};

/* One producer can change dimensions. Consumers can retain or release leases
 * on any thread. At most one previous set of slots can have outstanding frames. */
struct i420_output_pool *i420_output_pool_create(unsigned slots_per_size, size_t max_frame_bytes);

/* Stop acquiring before destruction. Existing frame references remain valid
 * until released and keep their storage alive after the pool owner closes. */
void i420_output_pool_destroy(struct i420_output_pool *pool);

/* On success the producer owns one frame reference and may write packed pixels
 * before publication. Failure leaves *frame unchanged. */
enum i420_output_result i420_output_pool_acquire(struct i420_output_pool *pool, unsigned width,
                                                unsigned height, struct i420_output_frame **frame);
unsigned i420_output_pool_generations(struct i420_output_pool *pool);

/* Hold a live reference during access. Once published, the frame is immutable
 * until all readers release it. The last release lets the producer reuse it. */
uint8_t *i420_output_frame_pixels(struct i420_output_frame *frame);
size_t i420_output_frame_size(const struct i420_output_frame *frame);
struct i420_output_frame *i420_output_frame_retain(struct i420_output_frame *frame);
void i420_output_frame_release(struct i420_output_frame *frame);

#ifdef __cplusplus
}
#endif
#endif
