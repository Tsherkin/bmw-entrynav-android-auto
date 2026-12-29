// SPDX-License-Identifier: GPL-3.0-or-later
// Public legacy GStreamer CPU decoder used by the offline fixtures.
#include "gst010_cpu_decoder.h"
#include "gst010_video_bridge.h"

#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
#include <stdio.h>

enum { MAX_WIDTH = 1920, MAX_HEIGHT = 1080 };

struct gst010_cpu_decoder {
    GstElement *pipeline;
    GstAppSrc *source;
    gst010_cpu_sink sink;
    void *context;
    struct i420_output_pool *output_pool;
    gboolean owns_output_pool;
    struct gst010_input_budget *input;
    gboolean input_blocked;
    gboolean finished;
    gboolean completed;
};

static GstFlowReturn deliver_picture(GstAppSink *sink, gpointer user_data) {
    struct gst010_cpu_decoder *decoder = user_data;
    GstBuffer *buffer = gst_app_sink_pull_buffer(sink);
    if (!buffer) return GST_FLOW_ERROR;

    GstFlowReturn result = GST_FLOW_ERROR;
    struct i420_output_frame *storage = NULL;
    GstCaps *caps = GST_BUFFER_CAPS(buffer);
    GstVideoFormat format;
    gint width, height;
    if (!caps || !gst_video_format_parse_caps(caps, &format, &width, &height) || format != GST_VIDEO_FORMAT_I420 ||
        width <= 0 || width > MAX_WIDTH || height <= 0 || height > MAX_HEIGHT || (width & 1) || (height & 1))
        goto done;

    /* Only the public decoder's default CPU layout has been verified here. */
    struct gst010_cpu_layout layout;
    for (gint plane = 0; plane < 3; ++plane) {
        const gint stride = gst_video_format_get_row_stride(format, plane, width);
        const gint offset = gst_video_format_get_component_offset(format, plane, width, height);
        if (stride <= 0 || offset < 0) goto done;
        layout.strides[plane] = (size_t)stride;
        layout.offsets[plane] = (size_t)offset;
    }
    if (i420_output_pool_acquire(decoder->output_pool, (unsigned)width, (unsigned)height, &storage) != I420_OUTPUT_OK)
        goto done;
    guint8 *pixels = i420_output_frame_pixels(storage);
    struct gst010_packed_picture packed;
    if (!gst010_copy_i420(buffer, &layout, NULL, pixels, i420_output_frame_size(storage), &packed)) goto done;

    const struct gst010_cpu_picture picture = {
        pixels, packed.size, packed.width, packed.height, packed.timestamp,
        {layout.strides[0], layout.strides[1], layout.strides[2]}, storage
    };
    if (decoder->sink(decoder->context, &picture)) result = GST_FLOW_OK;
done:
    i420_output_frame_release(storage);
    gst_buffer_unref(buffer);
    return result;
}

static gboolean load_plugin(const char *path) {
    GError *error = NULL;
    GstPlugin *plugin = gst_plugin_load_file(path, &error);
    if (!plugin) {
        if (error) {
            fprintf(stderr, "Plugin load: %s\n", error->message);
            g_error_free(error);
        }
        return FALSE;
    }
    gst_object_unref(plugin);
    return TRUE;
}

static gboolean factory_absent(const char *name) {
    GstElementFactory *factory = gst_element_factory_find(name);
    if (!factory) return TRUE;
    gst_object_unref(factory);
    return FALSE;
}

int gst010_cpu_load_plugins(const char *app, const char *ffmpeg) {
    gst_init(NULL, NULL);
    return factory_absent("appsrc") && factory_absent("ffdec_h264") && load_plugin(app) && load_plugin(ffmpeg);
}

struct gst010_cpu_decoder *gst010_cpu_create_with_pool(gst010_cpu_sink sink, void *context, size_t input_capacity,
                                                       struct i420_output_pool *pool) {
    if (!sink || !pool) return NULL;
    struct gst010_cpu_decoder *decoder = g_try_new0(struct gst010_cpu_decoder, 1);
    if (!decoder) return NULL;
    decoder->sink = sink;
    decoder->context = context;
    decoder->output_pool = pool;
    decoder->input = gst010_input_budget_create(input_capacity);
    decoder->pipeline = gst_pipeline_new("arm-legacy-h264-decode");
    GstElement *source = gst_element_factory_make("appsrc", "compressed");
    GstElement *software = gst_element_factory_make("ffdec_h264", "software-decoder");
    GstElement *output = gst_element_factory_make("appsink", "decoded");
    if (!decoder->input || !decoder->pipeline || !source || !software || !output) {
        if (source) gst_object_unref(source);
        if (software) gst_object_unref(software);
        if (output) gst_object_unref(output);
        gst010_cpu_destroy(decoder);
        return NULL;
    }
    gst_bin_add_many(GST_BIN(decoder->pipeline), source, software, output, NULL);
    decoder->source = GST_APP_SRC(source);
    GstCaps *caps = gst_caps_new_simple("video/x-h264", "stream-format", G_TYPE_STRING, "byte-stream",
                                       "alignment", G_TYPE_STRING, "au",
                                       "framerate", GST_TYPE_FRACTION, 30, 1, NULL);
    gst_app_src_set_caps(decoder->source, caps);
    gst_caps_unref(caps);
    g_object_set(source, "format", GST_FORMAT_TIME, "block", FALSE, "max-bytes", (guint64)0, NULL);
    g_object_set(output, "sync", FALSE, "enable-last-buffer", FALSE, NULL);
    GstAppSinkCallbacks callbacks = { .new_buffer = deliver_picture };
    gst_app_sink_set_callbacks(GST_APP_SINK(output), &callbacks, decoder, NULL);

    if (!gst_element_link_many(source, software, output, NULL) ||
        gst_element_set_state(decoder->pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        gst010_cpu_destroy(decoder);
        return NULL;
    }
    return decoder;
}

struct gst010_cpu_decoder *gst010_cpu_create(gst010_cpu_sink sink, void *context, size_t input_capacity) {
    struct i420_output_pool *pool = i420_output_pool_create(GST010_CPU_OUTPUT_SLOTS, GST010_CPU_MAX_FRAME_BYTES);
    struct gst010_cpu_decoder *decoder = gst010_cpu_create_with_pool(sink, context, input_capacity, pool);
    if (decoder) decoder->owns_output_pool = TRUE;
    else i420_output_pool_destroy(pool);
    return decoder;
}

static void input_block_changed(GstPad *pad, gboolean blocked, gpointer context) {
    (void)pad;
    (void)blocked;
    (void)context;
}

int gst010_cpu_set_input_blocked(struct gst010_cpu_decoder *decoder, int blocked) {
    if (!decoder || decoder->finished) return FALSE;
    const gboolean block = blocked != 0;
    if (decoder->input_blocked == block) return TRUE;
    GstPad *pad = gst_element_get_static_pad(GST_ELEMENT(decoder->source), "src");
    if (!pad) return FALSE;
    const gboolean changed = gst_pad_set_blocked_async(pad, block, input_block_changed, NULL);
    gst_object_unref(pad);
    if (changed) decoder->input_blocked = block;
    return changed;
}

enum gst010_cpu_submit_result gst010_cpu_submit(struct gst010_cpu_decoder *decoder, const uint8_t *unit,
                                                size_t bytes, uint64_t timestamp_ns) {
    if (!decoder || decoder->finished) return GST010_CPU_REJECTED;
    switch (gst010_try_access_unit(decoder->input, decoder->source, unit, bytes, timestamp_ns)) {
    case GST010_ACCEPTED: return GST010_CPU_ACCEPTED;
    case GST010_FULL: return GST010_CPU_FULL;
    case GST010_REJECTED: return GST010_CPU_REJECTED;
    }
    return GST010_CPU_REJECTED;
}

int gst010_cpu_finish(struct gst010_cpu_decoder *decoder) {
    if (!decoder || decoder->input_blocked) return FALSE;
    if (decoder->finished) return decoder->completed;
    decoder->finished = TRUE;
    if (gst_app_src_end_of_stream(decoder->source) == GST_FLOW_OK) {
        GstBus *bus = gst_element_get_bus(decoder->pipeline);
        GstMessage *message = gst_bus_timed_pop_filtered(bus, 8 * GST_SECOND, GST_MESSAGE_EOS | GST_MESSAGE_ERROR);
        decoder->completed = message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS;
        if (message && !decoder->completed) {
            GError *error = NULL;
            gst_message_parse_error(message, &error, NULL);
            if (error) {
                fprintf(stderr, "Decoder pipeline: %s\n", error->message);
                g_error_free(error);
            }
        }
        if (message) gst_message_unref(message);
        gst_object_unref(bus);
    }
    gst_element_set_state(decoder->pipeline, GST_STATE_NULL);
    return decoder->completed;
}

void gst010_cpu_destroy(struct gst010_cpu_decoder *decoder) {
    if (!decoder) return;
    if (decoder->pipeline) {
        if (decoder->input_blocked) gst010_cpu_set_input_blocked(decoder, FALSE);
        gst_element_set_state(decoder->pipeline, GST_STATE_NULL);
        gst_object_unref(decoder->pipeline);
    }
    gst010_input_budget_destroy(decoder->input);
    if (decoder->owns_output_pool) i420_output_pool_destroy(decoder->output_pool);
    g_free(decoder);
}
