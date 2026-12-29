// SPDX-License-Identifier: GPL-3.0-or-later
#include "gst010_video_bridge.h"

#include <gst/video/video.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { MIN_BUFFER_CHARGE = 256, MAX_ACCESS_UNIT = 4 * 1024 * 1024 };

struct gst010_input_budget {
    unsigned capacity;
    atomic_uint used;
    atomic_uint references;
};

struct buffer_credit {
    struct gst010_input_budget *budget;
    unsigned charge;
};

static gboolean annex_b_unit(const guint8 *data, size_t size)
{
    return data && size >= 4 && size <= MAX_ACCESS_UNIT && data[0] == 0 && data[1] == 0 &&
           (data[2] == 1 || (size >= 5 && data[2] == 0 && data[3] == 1));
}

static GstBuffer *copy_access_unit(const guint8 *data, size_t size, GstClockTime timestamp)
{
    GstBuffer *buffer = gst_buffer_try_new_and_alloc((guint)size);
    if (buffer) {
        memcpy(GST_BUFFER_DATA(buffer), data, size);
        GST_BUFFER_TIMESTAMP(buffer) = timestamp;
    }
    return buffer;
}

GstFlowReturn gst010_push_access_unit(GstAppSrc *source, const guint8 *data, size_t size, GstClockTime timestamp)
{
    if (!source || !annex_b_unit(data, size)) return GST_FLOW_ERROR;
    GstBuffer *buffer = copy_access_unit(data, size, timestamp);
    return buffer ? gst_app_src_push_buffer(source, buffer) : GST_FLOW_ERROR;
}

struct gst010_input_budget *gst010_input_budget_create(size_t capacity)
{
    if (capacity < MIN_BUFFER_CHARGE || capacity > MAX_ACCESS_UNIT) return NULL;
    struct gst010_input_budget *budget = malloc(sizeof(*budget));
    if (!budget) return NULL;
    budget->capacity = (unsigned)capacity;
    atomic_init(&budget->used, 0);
    atomic_init(&budget->references, 1);
    return budget;
}

void gst010_input_budget_destroy(struct gst010_input_budget *budget)
{
    if (budget && atomic_fetch_sub_explicit(&budget->references, 1, memory_order_acq_rel) == 1)
        free(budget);
}

size_t gst010_input_budget_used(const struct gst010_input_budget *budget)
{
    return atomic_load_explicit(&budget->used, memory_order_acquire);
}

static void return_credit(gpointer user_data, GstMiniObject *retired)
{
    (void)retired;
    struct buffer_credit *credit = user_data;
    struct gst010_input_budget *budget = credit->budget;
    atomic_fetch_sub_explicit(&budget->used, credit->charge, memory_order_release);
    free(credit);
    gst010_input_budget_destroy(budget);
}

enum gst010_admission gst010_try_access_unit(struct gst010_input_budget *budget, GstAppSrc *source,
                                              const guint8 *data, size_t size, GstClockTime timestamp)
{
    if (!budget || !source || !annex_b_unit(data, size)) return GST010_REJECTED;
    /* Bound both bytes and the number of tiny buffers retained by appsrc. */
    unsigned charge = size < MIN_BUFFER_CHARGE ? MIN_BUFFER_CHARGE : (unsigned)size;
    if (charge > budget->capacity) return GST010_REJECTED;
    if (charge > budget->capacity - gst010_input_budget_used(budget)) return GST010_FULL;

    struct buffer_credit *credit = malloc(sizeof(*credit));
    if (!credit) return GST010_REJECTED;
    GstBuffer *buffer = copy_access_unit(data, size, timestamp);
    if (!buffer) {
        free(credit);
        return GST010_REJECTED;
    }
    *credit = (struct buffer_credit){budget, charge};
    /* There is one producer. Other threads can only return credit between the
     * limit check and increment. The buffer owns its credit after this point. */
    atomic_fetch_add_explicit(&budget->references, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&budget->used, charge, memory_order_relaxed);
    gst_mini_object_weak_ref((GstMiniObject *)buffer, return_credit, credit);
    return gst_app_src_push_buffer(source, buffer) == GST_FLOW_OK ? GST010_ACCEPTED : GST010_REJECTED;
}

gboolean gst010_copy_i420(GstBuffer *buffer, const struct gst010_cpu_layout *layout,
                          const struct i420_crop *crop, guint8 *packed, size_t capacity,
                          struct gst010_packed_picture *result)
{
    if (!buffer || !layout || !packed || !result || !GST_BUFFER_DATA(buffer))
        return FALSE;

    GstCaps *caps = gst_buffer_get_caps(buffer);
    if (!caps)
        return FALSE;
    GstVideoFormat format;
    int width, height;
    gboolean valid = gst_caps_is_fixed(caps) && gst_video_format_parse_caps(caps, &format, &width, &height) &&
        format == GST_VIDEO_FORMAT_I420 && width >= 2 && width <= 1920 && height >= 2 && height <= 1080;
    gst_caps_unref(caps);
    if (!valid)
        return FALSE;

    size_t total = GST_BUFFER_SIZE(buffer);
    struct i420_image image = {.width = (size_t)width, .height = (size_t)height};
    for (unsigned plane = 0; plane < 3; ++plane) {
        size_t offset = layout->offsets[plane];
        size_t end = plane < 2 ? layout->offsets[plane + 1] : total;
        if (offset >= end || end > total)
            return FALSE;
        image.planes[plane] = (struct i420_plane){GST_BUFFER_DATA(buffer) + offset, end - offset,
                                                  layout->strides[plane]};
    }
    const struct i420_crop whole = {0, 0, (size_t)width, (size_t)height};
    const struct i420_crop *visible = crop ? crop : &whole;
    if (!i420_pack_crop(&image, visible, packed, capacity))
        return FALSE;
    *result = (struct gst010_packed_picture){visible->width, visible->height,
                                            i420_packed_size(visible->width, visible->height),
                                            GST_BUFFER_TIMESTAMP(buffer)};
    return TRUE;
}
