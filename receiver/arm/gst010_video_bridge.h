// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRYNAV_GST010_VIDEO_BRIDGE_H
#define ENTRYNAV_GST010_VIDEO_BRIDGE_H

#include <gst/app/gstappsrc.h>
#include "i420_pack.h"

struct gst010_cpu_layout {
    size_t offsets[3]; /* Byte offsets into the GstBuffer's linear data, Y/U/V order. */
    size_t strides[3]; /* Positive byte strides verified by the caller. */
};

struct gst010_packed_picture {
    unsigned width;
    unsigned height;
    size_t size;
    GstClockTime timestamp;
};

/* Queue a caller-identified full Annex B access unit on the media producer.
 * This copies the source bytes and transfers the new buffer to appsrc. The
 * caller owns source state, caps, flow policy and source timestamp conversion.
 */
GstFlowReturn gst010_push_access_unit(GstAppSrc *source, const guint8 *data, size_t size, GstClockTime timestamp);

enum gst010_admission {
    GST010_ACCEPTED,
    GST010_FULL,
    GST010_REJECTED
};

struct gst010_input_budget;
struct gst010_input_budget *gst010_input_budget_create(size_t capacity);
void gst010_input_budget_destroy(struct gst010_input_budget *budget);
size_t gst010_input_budget_used(const struct gst010_input_budget *budget);

/* Single producer, with appsrc configured for block=FALSE. The budget accounts
 * for the input buffer until its last reference is released. Full does not
 * acquire bytes or transfer ownership. */
enum gst010_admission gst010_try_access_unit(struct gst010_input_budget *budget, GstAppSrc *source,
                                              const guint8 *data, size_t size, GstClockTime timestamp);

/* Copy a borrowed decoded 0.10 buffer before its reference is released. The
 * decoder must provide verified top-down CPU planes and crop metadata (if any).
 * This copies samples as given. Color and buffer-ownership decisions are separate.
 */
gboolean gst010_copy_i420(GstBuffer *buffer, const struct gst010_cpu_layout *layout,
                          const struct i420_crop *crop, guint8 *packed, size_t capacity,
                          struct gst010_packed_picture *result);

#endif
