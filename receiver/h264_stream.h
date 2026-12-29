// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRYNAV_H264_STREAM_H
#define ENTRYNAV_H264_STREAM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct h264_stream;

#define H264_PTS_UNKNOWN INT64_MIN

struct h264_picture {
    int width;
    int height;
    int pixel_format;
    const uint8_t *pixels;
    size_t size;
    int64_t pts;
};

/* The packed picture is borrowed for the callback. One means accepted. */
typedef int (*h264_picture_sink)(void *user, const struct h264_picture *picture);

struct h264_stream *h264_stream_create(h264_picture_sink sink, void *user);
int h264_stream_push(struct h264_stream *stream, const uint8_t *data, size_t size);
/* Supply one complete Annex B access unit per call. PTS retains caller units.
   Use one input mode per stream. Raw byte chunks have unknown PTS. */
int h264_stream_push_access_unit(struct h264_stream *stream, const uint8_t *data, size_t size, int64_t pts);
int h264_stream_finish(struct h264_stream *stream);
const char *h264_stream_error(const struct h264_stream *stream);
void h264_stream_destroy(struct h264_stream *stream);

#ifdef __cplusplus
}
#endif
#endif
