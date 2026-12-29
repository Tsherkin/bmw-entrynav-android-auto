// SPDX-License-Identifier: GPL-3.0-or-later
/* Incremental PC software decoder for the offline receiver. */
#include "h264_stream.h"

#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>

enum { INPUT_BLOCK = 64 * 1024, PARSER_LIMIT = 4 * 1024 * 1024, PICTURE_LIMIT = 64 * 1024 * 1024 };
enum input_mode { INPUT_UNSET, INPUT_BYTES, INPUT_ACCESS_UNITS };

_Static_assert(H264_PTS_UNKNOWN == AV_NOPTS_VALUE, "PTS sentinel must be preserved by libavcodec");

struct h264_stream {
    AVCodecContext *decoder;
    AVCodecParserContext *parser;
    AVFrame *frame;
    AVPacket *packet;
    h264_picture_sink sink;
    void *user;
    const char *error;
    int finished;
    enum input_mode mode;
    unsigned frames;
    size_t pending_bytes;
    uint8_t *pixels;
    unsigned pixel_capacity;
    uint8_t input[INPUT_BLOCK + AV_INPUT_BUFFER_PADDING_SIZE];
};

static int fail(struct h264_stream *stream, const char *reason) {
    stream->error = reason;
    return 0;
}

void h264_stream_destroy(struct h264_stream *stream) {
    if (!stream) return;
    av_free(stream->pixels);
    av_packet_free(&stream->packet);
    av_frame_free(&stream->frame);
    if (stream->parser) av_parser_close(stream->parser);
    avcodec_free_context(&stream->decoder);
    av_free(stream);
}

struct h264_stream *h264_stream_create(h264_picture_sink sink, void *user) {
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec || !sink) return NULL;
    struct h264_stream *stream = av_mallocz(sizeof(*stream));
    if (!stream) return NULL;
    stream->sink = sink;
    stream->user = user;
    stream->decoder = avcodec_alloc_context3(codec);
    stream->parser = av_parser_init(AV_CODEC_ID_H264);
    stream->frame = av_frame_alloc();
    stream->packet = av_packet_alloc();
    if (stream->decoder && stream->parser && stream->frame && stream->packet) {
        stream->decoder->max_pixels = 1920 * 1080;
        stream->decoder->thread_count = 1;
        if (avcodec_open2(stream->decoder, codec, NULL) >= 0) return stream;
    }
    h264_stream_destroy(stream);
    return NULL;
}

static int receive_pictures(struct h264_stream *stream) {
    AVFrame *frame = stream->frame;
    for (;;) {
        int result = avcodec_receive_frame(stream->decoder, frame);
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return 1;
        if (result < 0) return fail(stream, "H.264 decode failed");
        int size = av_image_get_buffer_size(frame->format, frame->width, frame->height, 1);
        if (size <= 0 || size > PICTURE_LIMIT) return fail(stream, "Decoded picture exceeds bounds");
        av_fast_malloc(&stream->pixels, &stream->pixel_capacity, size);
        if (!stream->pixels) return fail(stream, "Picture allocation failed");
        int copied = av_image_copy_to_buffer(stream->pixels, size, (const uint8_t *const *)frame->data,
                                             frame->linesize, frame->format, frame->width, frame->height, 1);
        if (copied != size) return fail(stream, "Picture packing failed");
        struct h264_picture picture = {frame->width, frame->height, frame->format,
                                       stream->pixels, (size_t)size, frame->pts};
        int accepted = stream->sink(stream->user, &picture);
        av_frame_unref(frame);
        if (!accepted) return fail(stream, "Picture sink rejected frame");
        ++stream->frames;
    }
}

static int send_packet(struct h264_stream *stream, AVPacket *packet) {
    int result = avcodec_send_packet(stream->decoder, packet);
    if (result == AVERROR(EAGAIN)) {
        if (!receive_pictures(stream)) return 0;
        result = avcodec_send_packet(stream->decoder, packet);
    }
    if (result < 0) return fail(stream, "H.264 packet rejected");
    return receive_pictures(stream);
}

static int parse_block(struct h264_stream *stream, const uint8_t *data, int size) {
    int previous_did_not_consume = 0;
    while (size) {
        AVPacket *packet = stream->packet;
        int used = av_parser_parse2(stream->parser, stream->decoder, &packet->data, &packet->size,
                                    data, size, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (used < 0 || used > size || (!used && (!packet->size || previous_did_not_consume)))
            return fail(stream, "H.264 parser did not make progress");
        previous_did_not_consume = used == 0;
        data += used;
        size -= used;
        stream->pending_bytes += used;
        if (stream->pending_bytes > PARSER_LIMIT || packet->size > PARSER_LIMIT)
            return fail(stream, "H.264 parser buffer exceeds bounds");
        if (packet->size) {
            if (!send_packet(stream, packet)) return 0;
            stream->pending_bytes = 0;
        }
    }
    return 1;
}

static int select_input(struct h264_stream *stream, const uint8_t *data, size_t size, enum input_mode mode) {
    if (stream->error) return 0;
    if (stream->finished || !data || !size || size > PARSER_LIMIT)
        return fail(stream, "Invalid H.264 stream input");
    if (stream->mode != INPUT_UNSET && stream->mode != mode)
        return fail(stream, "H.264 input boundaries changed during stream");
    stream->mode = mode;
    return 1;
}

int h264_stream_push(struct h264_stream *stream, const uint8_t *data, size_t size) {
    if (!select_input(stream, data, size, INPUT_BYTES)) return 0;
    while (size) {
        size_t chunk = size < INPUT_BLOCK ? size : INPUT_BLOCK;
        memcpy(stream->input, data, chunk);
        memset(stream->input + chunk, 0, AV_INPUT_BUFFER_PADDING_SIZE);
        if (!parse_block(stream, stream->input, (int)chunk)) return 0;
        data += chunk;
        size -= chunk;
    }
    return 1;
}

int h264_stream_push_access_unit(struct h264_stream *stream, const uint8_t *data, size_t size, int64_t pts) {
    if (!select_input(stream, data, size, INPUT_ACCESS_UNITS)) return 0;
    AVPacket *packet = stream->packet;
    if (av_new_packet(packet, (int)size) < 0) return fail(stream, "Access unit allocation failed");
    memcpy(packet->data, data, size);
    packet->pts = pts;
    int accepted = send_packet(stream, packet);
    av_packet_unref(packet);
    return accepted;
}

int h264_stream_finish(struct h264_stream *stream) {
    if (stream->error) return 0;
    if (stream->finished) return 1;
    stream->finished = 1;
    if (stream->mode == INPUT_BYTES) {
        AVPacket *packet = stream->packet;
        int used = av_parser_parse2(stream->parser, stream->decoder, &packet->data, &packet->size,
                                   NULL, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (used < 0 || packet->size > PARSER_LIMIT) return fail(stream, "H.264 parser flush failed");
        if (packet->size && !send_packet(stream, packet)) return 0;
    }
    if (!send_packet(stream, NULL)) return 0;
    return stream->frames ? 1 : fail(stream, "No decoded frames");
}

const char *h264_stream_error(const struct h264_stream *stream) {
    return stream->error;
}
