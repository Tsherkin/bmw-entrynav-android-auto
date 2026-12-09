// SPDX-License-Identifier: GPL-3.0-or-later
/* CPU-plane normalization. Port geometry alone does not establish plane layout. */
#include "i420_pack.h"

#include <string.h>

size_t i420_packed_size(size_t width, size_t height) {
    if (!width || !height || width % 2 || height % 2 || width > SIZE_MAX / height)
        return 0;
    const size_t luma = width * height;
    if (luma / 2 > SIZE_MAX - luma) return 0;
    return luma + luma / 2;
}

static int valid_plane(const struct i420_plane *plane, size_t width, size_t height) {
    if (!plane->data || plane->stride < width || plane->bytes < width) return 0;
    /* Check before multiplying. The last active row may end at bytes. */
    return height - 1 <= (plane->bytes - width) / plane->stride;
}

int i420_pack_crop(const struct i420_image *image, const struct i420_crop *crop,
                   uint8_t *destination, size_t capacity) {
    if (!image || !crop || !destination) return 0;
    const size_t required = i420_packed_size(crop->width, crop->height);
    if (!required || required > capacity || crop->left % 2 || crop->top % 2 ||
        crop->left > image->width || crop->width > image->width - crop->left ||
        crop->top > image->height || crop->height > image->height - crop->top)
        return 0;

    const size_t chroma_width = image->width / 2 + image->width % 2;
    const size_t chroma_height = image->height / 2 + image->height % 2;
    if (!valid_plane(&image->planes[0], image->width, image->height) ||
        !valid_plane(&image->planes[1], chroma_width, chroma_height) ||
        !valid_plane(&image->planes[2], chroma_width, chroma_height))
        return 0;

    for (size_t index = 0; index < 3; ++index) {
        const struct i420_plane *plane = &image->planes[index];
        const size_t subsample = index ? 2 : 1;
        const size_t left = crop->left / subsample;
        const size_t top = crop->top / subsample;
        const size_t width = crop->width / subsample;
        const size_t height = crop->height / subsample;
        for (size_t row = 0; row < height; ++row) {
            const uint8_t *source = plane->data + (top + row) * plane->stride + left;
            memcpy(destination, source, width);
            destination += width;
        }
    }
    return 1;
}
