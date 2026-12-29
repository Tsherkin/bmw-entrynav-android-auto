// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRYNAV_GST010_CPU_DECODER_H
#define ENTRYNAV_GST010_CPU_DECODER_H

#include <stddef.h>
#include <stdint.h>
#include "i420_output_pool.h"

#ifdef __cplusplus
extern "C" {
#endif

struct gst010_cpu_decoder;

enum { GST010_CPU_OUTPUT_SLOTS = 2, GST010_CPU_MAX_FRAME_BYTES = 1920 * 1080 * 3 / 2 };

enum gst010_cpu_submit_result {
    GST010_CPU_REJECTED,
    GST010_CPU_ACCEPTED,
    GST010_CPU_FULL
};

struct gst010_cpu_picture {
    const uint8_t *pixels;
    size_t bytes;
    unsigned width;
    unsigned height;
    uint64_t timestamp_ns;
    size_t source_strides[3];
    struct i420_output_frame *storage;
};

/* Called on the GStreamer streaming thread. The picture borrows packed pixels
 * until the callback returns. Retain its storage before returning to keep
 * the pixels live. Copy the metadata separately. Return zero to fail the pipeline. */
typedef int (*gst010_cpu_sink)(void *context, const struct gst010_cpu_picture *picture);

/* Load the public app and FFmpeg plugins in the offline runtime once. */
int gst010_cpu_load_plugins(const char *app, const char *ffmpeg);
struct gst010_cpu_decoder *gst010_cpu_create(gst010_cpu_sink sink, void *context, size_t input_capacity);
/* The caller keeps the shared pool open until this decoder and any replacement
 * have stopped. Frame leases can outlive both the decoder and pool owner. */
struct gst010_cpu_decoder *gst010_cpu_create_with_pool(gst010_cpu_sink sink, void *context, size_t input_capacity,
                                                       struct i420_output_pool *pool);
/* Lab-only source stall. Changes the pad's block request without waiting for the streaming thread. */
int gst010_cpu_set_input_blocked(struct gst010_cpu_decoder *decoder, int blocked);
/* Producer only. A full result keeps ownership with the caller and never waits
 * for the streaming thread to release a buffer. */
enum gst010_cpu_submit_result gst010_cpu_submit(struct gst010_cpu_decoder *decoder, const uint8_t *unit,
                                                size_t bytes, uint64_t timestamp_ns);
/* Drain the public pipeline. When this returns, the sink receives no more
 * pictures. Only the producer calls finish or destroy. */
int gst010_cpu_finish(struct gst010_cpu_decoder *decoder);
void gst010_cpu_destroy(struct gst010_cpu_decoder *decoder);

#ifdef __cplusplus
}
#endif
#endif
