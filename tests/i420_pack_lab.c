// SPDX-License-Identifier: GPL-3.0-or-later
/* CPU-only checks and padding fixture for the headless GLES2 lab. */
#include "i420_pack.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void require(int condition, const char *message) {
    if (condition) return;
    fprintf(stderr, "%s\n", message);
    exit(1);
}

static void rejected(const struct i420_image *image, const struct i420_crop *crop, size_t capacity) {
    uint8_t output[96];
    memset(output, 0xa5, sizeof(output));
    require(capacity <= sizeof(output), "Invalid test capacity");
    require(!i420_pack_crop(image, crop, output, capacity), "Invalid plane or crop was accepted");
    for (size_t i = 0; i < sizeof(output); ++i)
        require(output[i] == 0xa5, "Rejected input altered destination");
}

static void fill_plane(uint8_t *data, size_t bytes, size_t width, size_t height, size_t stride, uint8_t first) {
    memset(data, 0xee, bytes);
    for (size_t row = 0; row < height; ++row)
        for (size_t column = 0; column < width; ++column)
            data[row * stride + column] = first + 10 * row + column;
}

static void unit_cases(void) {
    const uint8_t packed[] = {11, 12, 13, 14, 110, 210};
    const struct i420_image minimal = {2, 2, {{packed, 4, 2}, {packed + 4, 1, 1}, {packed + 5, 1, 1}}};
    const struct i420_crop tiny = {0, 0, 2, 2};
    uint8_t output[16];
    memset(output, 0xa5, sizeof(output));
    require(i420_packed_size(2, 2) == sizeof(packed) &&
            i420_pack_crop(&minimal, &tiny, output, sizeof(output)) &&
            !memcmp(output, packed, sizeof(packed)), "Contiguous 2x2 picture changed");
    for (size_t i = sizeof(packed); i < sizeof(output); ++i)
        require(output[i] == 0xa5, "Bytes outside crop were overwritten");
    puts("packed_2x2_and_destination_tail");

    uint8_t y[63], u[18], v[14];
    fill_plane(y, sizeof(y), 8, 6, 11, 0);
    fill_plane(u, sizeof(u), 4, 3, 7, 80);
    fill_plane(v, sizeof(v), 4, 3, 5, 160);
    const struct i420_image image = {8, 6, {{y, sizeof(y), 11}, {u, sizeof(u), 7}, {v, sizeof(v), 5}}};
    const struct i420_crop center = {2, 2, 4, 2};
    const uint8_t expected_center[] = {22, 23, 24, 25, 32, 33, 34, 35, 91, 92, 171, 172};
    require(i420_pack_crop(&image, &center, output, sizeof(expected_center)) &&
            !memcmp(output, expected_center, sizeof(expected_center)), "Aligned center crop changed samples or plane order");
    puts("center_crop_with_independent_plane_strides");

    const struct i420_crop edge = {6, 4, 2, 2};
    const uint8_t expected_edge[] = {46, 47, 56, 57, 103, 183};
    require(i420_pack_crop(&image, &edge, output, sizeof(expected_edge)) &&
            !memcmp(output, expected_edge, sizeof(expected_edge)), "Crop at last active bytes was rejected or changed");
    puts("bottom_right_crop_without_final_row_padding");

    struct i420_image odd = image;
    odd.width = 7;odd.height = 5;odd.planes[0].bytes = 51;
    require(i420_pack_crop(&odd, &center, output, sizeof(expected_center)) &&
            !memcmp(output, expected_center, sizeof(expected_center)), "Even crop on odd source geometry changed");
    puts("even_crop_from_odd_source_geometry");
    for (size_t index = 1; index < 3; ++index) {
        struct i420_image invalid = odd;
        --invalid.planes[index].bytes;
        rejected(&invalid, &center, sizeof(output));
    }
    puts("odd_source_requires_complete_ceil_sized_chroma_planes");

    for (size_t index = 0; index < 3; ++index) {
        struct i420_image short_plane = image;
        --short_plane.planes[index].bytes;
        rejected(&short_plane, &center, sizeof(output));
    }
    puts("each_truncated_plane_rejected_before_copy");

    for (size_t index = 0; index < 3; ++index) {
        struct i420_image invalid = image;
        invalid.planes[index].stride = (index ? 4 : 8) - 1;
        rejected(&invalid, &center, sizeof(output));
        invalid.planes[index].stride = 0;
        rejected(&invalid, &center, sizeof(output));
    }
    puts("zero_and_short_strides_rejected_for_each_plane");

    struct i420_image overflow = image;
    overflow.planes[0].stride = SIZE_MAX;
    rejected(&overflow, &center, sizeof(output));
    require(!i420_packed_size(SIZE_MAX - 1, 2) && !i420_packed_size(SIZE_MAX / 2 - 1, 2),
            "Overflowed I420 buffer size accepted");
    puts("overflow_guards_on_row_extent_and_packed_size");

    const struct i420_crop outside[] = {{4, 2, 6, 2}, {2, 4, 4, 4}, {SIZE_MAX - 1, 0, 4, 2},
                                        {0, SIZE_MAX - 1, 4, 2}};
    for (size_t i = 0; i < sizeof(outside) / sizeof(outside[0]); ++i)
        rejected(&image, &outside[i], sizeof(output));
    puts("out_of_bounds_and_wrapping_crop_coordinates_rejected");

    const struct i420_crop unaligned[] = {{1, 0, 2, 2}, {0, 1, 2, 2}, {0, 0, 3, 2}, {0, 0, 2, 3},
                                         {0, 0, 0, 2}, {0, 0, 2, 0}};
    for (size_t i = 0; i < sizeof(unaligned) / sizeof(unaligned[0]); ++i)
        rejected(&image, &unaligned[i], sizeof(output));
    puts("odd_or_empty_crop_rejected");

    struct i420_image missing = image;
    missing.planes[2].data = NULL;
    rejected(&missing, &center, sizeof(output));
    rejected(NULL, &center, sizeof(output));
    rejected(&image, NULL, sizeof(output));
    require(!i420_pack_crop(&image, &center, NULL, sizeof(output)), "Null destination accepted");
    rejected(&image, &center, sizeof(expected_center) - 1);
    puts("null_source_destination_and_short_destination_rejected");

    uint8_t *buffer = malloc(576000);
    require(buffer != NULL, "Metadata test allocation failed");
    const struct i420_image mismatch = {800, 480, {
        {buffer, 384000, 799}, {buffer + 384000, 96000, 400}, {buffer + 480000, 96000, 400}}};
    rejected(&mismatch, &tiny, sizeof(output));
    free(buffer);
    puts("metadata_shape_800_wide_stride_799_rejected_as_direct_plane_view");
}

static size_t bounded_number(const char *argument, unsigned limit) {
    char *end = NULL;
    errno = 0;
    const unsigned long value = strtoul(argument, &end, 10);
    require(!errno && end != argument && !*end && value > 0 && value <= limit, "Invalid fixture dimension or frame count");
    return (size_t)value;
}

static void pad_roundtrip(const char *source_path, const char *target_path, size_t width, size_t height, size_t count) {
    const size_t bytes = i420_packed_size(width, height);
    require(bytes != 0, "Invalid decoded fixture geometry");
    const struct i420_crop crop = {2, 2, width, height};
    struct i420_image image = {width + 4, height + 4, {{0}}};
    uint8_t *planes[3];
    size_t offsets[3] = {0, width * height, width * height + width * height / 4};
    for (size_t index = 0; index < 3; ++index) {
        const size_t subsample = index ? 2 : 1;
        const size_t stride = image.width / subsample + 7 + index * 4;
        const size_t length = stride * (image.height / subsample);
        planes[index] = malloc(length);
        require(planes[index] != NULL, "Padded fixture allocation failed");
        image.planes[index] = (struct i420_plane){planes[index], length, stride};
    }
    uint8_t *source = malloc(bytes);
    uint8_t *packed = malloc(bytes);
    require(source && packed, "Packed fixture allocation failed");
    FILE *input = fopen(source_path, "rb");
    FILE *output = fopen(target_path, "wbx");
    require(input && output, "Cannot open decoded source or new normalized output");
    for (size_t frame = 0; frame < count; ++frame) {
        require(fread(source, 1, bytes, input) == bytes, "Short decoded fixture");
        for (size_t index = 0; index < 3; ++index) {
            const size_t subsample = index ? 2 : 1;
            const size_t stride = image.planes[index].stride;
            const size_t columns = width / subsample;
            memset(planes[index], 0x30 + (int)index, image.planes[index].bytes);
            for (size_t row = 0; row < height / subsample; ++row) {
                const size_t padded_row = (crop.top / subsample + row) * stride;
                memcpy(planes[index] + padded_row + crop.left / subsample,
                       source + offsets[index] + row * columns, columns);
            }
        }
        require(i420_pack_crop(&image, &crop, packed, bytes), "Padded frame could not be packed");
        require(fwrite(packed, 1, bytes, output) == bytes, "Packed output write failed");
    }
    require(fclose(output) == 0 && fclose(input) == 0, "Decoded fixture close failed");
    for (size_t index = 0; index < 3; ++index) free(planes[index]);
    free(packed);
    free(source);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "test")) {
        unit_cases();
        return 0;
    }
    require(argc == 6, "Usage: i420_pack_lab test | input.i420 output.i420 width height frame-count");
    pad_roundtrip(argv[1], argv[2], bounded_number(argv[3], 1920), bounded_number(argv[4], 1080),
                  bounded_number(argv[5], 8));
    return 0;
}
