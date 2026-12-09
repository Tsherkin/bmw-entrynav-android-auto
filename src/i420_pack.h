// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRYNAV_I420_PACK_H
#define ENTRYNAV_I420_PACK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct i420_plane {
    const uint8_t *data;
    size_t bytes;
    size_t stride;
};

struct i420_image {
    size_t width;
    size_t height;
    struct i420_plane planes[3]; /* Y, U, V */
};

struct i420_crop {
    size_t left;
    size_t top;
    size_t width;
    size_t height;
};

/* Size of an even-width, even-height packed frame, or zero on invalid size. */
size_t i420_packed_size(size_t width, size_t height);

/* Pack a crop into contiguous Y, U and V, with one byte per sample.
 * The source must describe complete top-down CPU planes with positive strides.
 * Odd source geometry uses ceil(width/2) by ceil(height/2) chroma. The crop
 * origin and extent must be even, so the original chroma samples stay aligned.
 * Final row padding is optional. The destination must not alias inputs.
 * Returns one on success, or zero without writing to destination.
 */
int i420_pack_crop(const struct i420_image *image, const struct i420_crop *crop,
                   uint8_t *destination, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
