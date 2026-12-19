/* quirewise-pixel: core contract tests (metadata, layout, allocation,
 * conversion, premultiplied alpha, pack/unpack, crop, errors).
 *
 * Expected byte arrays are hand-computed vectors determined before the
 * implementation.  This test only
 * includes the public header and never reads generated files or a reference
 * program. */

#include "test_support.h"

static void test_metadata(void) {
    QwPixelOptions po;
    QwPixelSampleOptions so;
    QwPixelCompositeOptions co;
    QwPixelImage zero_image;
    memset(&zero_image, 0, sizeof(zero_image));
    CHECK_EQ(qwpixel_abi_version(), QUIREWISE_PIXEL_ABI_VERSION);
    CHECK(strcmp(qwpixel_version_string(), "1.0.0") == 0);
    CHECK_EQ(qwpixel_format_channels(QW_PIXEL_GRAY8), 1);
    CHECK_EQ(qwpixel_format_channels(QW_PIXEL_RGB24), 3);
    CHECK_EQ(qwpixel_format_channels(QW_PIXEL_RGBA32), 4);
    CHECK_EQ(qwpixel_format_channels(QW_PIXEL_RGBA32_PREMUL), 4);
    CHECK_EQ(qwpixel_format_channels((QwPixelFormat)99), 0);
    CHECK_EQ(qwpixel_format_has_alpha(QW_PIXEL_GRAY8), 0);
    CHECK_EQ(qwpixel_format_has_alpha(QW_PIXEL_RGB24), 0);
    CHECK_EQ(qwpixel_format_has_alpha(QW_PIXEL_RGBA32), 1);
    CHECK_EQ(qwpixel_format_has_alpha(QW_PIXEL_RGBA32_PREMUL), 1);
    CHECK_EQ(qwpixel_format_is_premultiplied(QW_PIXEL_RGBA32), 0);
    CHECK_EQ(qwpixel_format_is_premultiplied(QW_PIXEL_RGBA32_PREMUL), 1);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_OK), "OK") == 0);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_ERR_INVALID_ARGUMENT),
                 "INVALID_ARGUMENT") == 0);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_ERR_OUT_OF_MEMORY),
                 "OUT_OF_MEMORY") == 0);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_ERR_UNSUPPORTED),
                 "UNSUPPORTED") == 0);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_ERR_RESOURCE_LIMIT),
                 "RESOURCE_LIMIT") == 0);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_ERR_CANCELLED),
                 "CANCELLED") == 0);
    CHECK(strcmp(qwpixel_status_name(QW_PIXEL_ERR_INTERNAL), "INTERNAL") == 0);
    CHECK(strcmp(qwpixel_status_name((QwPixelStatus)-99), "UNKNOWN") == 0);
    CHECK_EQ(qwpixel_image_is_valid(NULL), 0);
    CHECK_EQ(qwpixel_image_is_valid(&zero_image), 0);

    memset(&po, 0x5A, sizeof(po));
    qwpixel_options_init(&po);
    CHECK_EQ(po.struct_size, sizeof(po));
    CHECK_EQ(po.max_pixels, 0);
    CHECK_EQ(po.max_bytes, 0);
    CHECK(po.cancel == NULL);
    CHECK(po.cancel_context == NULL);
    memset(&so, 0x5A, sizeof(so));
    qwpixel_sample_options_init(&so);
    CHECK_EQ(so.struct_size, sizeof(so));
    CHECK_EQ(so.mode, QW_PIXEL_SAMPLE_AREA);
    CHECK_EQ(so.edge, QW_PIXEL_EDGE_CLAMP);
    CHECK_EQ(so.max_pixels, 0);
    CHECK_EQ(so.max_bytes, 0);
    memset(&co, 0x5A, sizeof(co));
    qwpixel_composite_options_init(&co);
    CHECK_EQ(co.struct_size, sizeof(co));
    CHECK_EQ(co.opacity, 255);
    qwpixel_options_init(NULL);
    qwpixel_sample_options_init(NULL);
    qwpixel_composite_options_init(NULL);
}

static void test_layout(void) {
    QwPixelImage image;
    uint8_t storage[64];
    memset(storage, 0, sizeof(storage));
    memset(&image, 0, sizeof(image));
    image.pixels = storage;
    image.width = 4;
    image.height = 2;
    image.format = QW_PIXEL_RGB24;
    image.stride = 12;
    image.size = 24;
    CHECK_EQ(qwpixel_image_is_valid(&image), 1);
    image.stride = 13;
    image.size = 26;
    CHECK_EQ(qwpixel_image_is_valid(&image), 1);
    image.size = 25;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.size = 26;
    image.stride = 11;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.stride = 12;
    image.size = 24;
    image.width = 0;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.width = 4;
    image.height = 0;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.height = 2;
    image.width = QW_PIXEL_MAX_DIMENSION + 1u;
    image.stride = (size_t)image.width * 3u;
    image.size = image.stride * 2u;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.width = 4;
    image.stride = 12;
    image.size = 24;
    image.format = (QwPixelFormat)77;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.format = QW_PIXEL_RGB24;
    image.pixels = NULL;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.pixels = storage;
    image.stride = SIZE_MAX;
    image.height = 2;
    image.size = 24;
    CHECK_EQ(qwpixel_image_is_valid(&image), 0);
    image.stride = 12;
    image.height = 2;
    image.size = 24;
    image.width = QW_PIXEL_MAX_DIMENSION;
    image.format = QW_PIXEL_GRAY8;
    image.stride = (size_t)image.width;
    image.height = 1;
    image.size = image.stride;
    CHECK_EQ(qwpixel_image_is_valid(&image), 1);
}

static int cancel_after_n_calls(void *context) {
    int *state = (int *)context;
    ++state[0];
    return state[0] >= state[1];
}

static void test_alloc(void) {
    QwPixelImage image;
    QwPixelOptions options;
    uint8_t sentinel[sizeof(QwPixelImage)];
    uint8_t zeroed[sizeof(QwPixelImage)];
    int state[2];
    size_t i;
    memset(zeroed, 0, sizeof(zeroed));

    memset(&image, 0, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 2, 2, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    CHECK_EQ(image.width, 2);
    CHECK_EQ(image.height, 2);
    CHECK_EQ(image.stride, 8);
    CHECK_EQ(image.size, 16);
    CHECK(image.pixels != NULL);
    for (i = 0; i < image.size; ++i) {
        CHECK_EQ(image.pixels[i], 0);
    }
    qwpixel_image_release(&image);
    CHECK(image.pixels == NULL);
    CHECK_EQ(image.size, 0);
    CHECK_EQ(image.stride, 0);
    CHECK_EQ(image.width, 0);
    CHECK_EQ(image.height, 0);
    CHECK_EQ(image.format, 0);
    qwpixel_image_release(&image); /* double release is safe */
    qwpixel_image_release(NULL);

    CHECK_STATUS(qwpixel_image_alloc(&image, 4, 3, QW_PIXEL_GRAY8, 5),
                 QW_PIXEL_OK);
    CHECK_EQ(image.stride, 5);
    CHECK_EQ(image.size, 15);
    for (i = 0; i < image.size; ++i) {
        CHECK_EQ(image.pixels[i], 0);
    }
    qwpixel_image_release(&image);

    /* Invalid arguments reset *out on every failure. */
    memset(sentinel, 0xAB, sizeof(sentinel));
    memcpy(&image, sentinel, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 0, 2, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(&image, zeroed, sizeof(image), "zeroed after width 0");
    memcpy(&image, sentinel, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 2, 0, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(&image, zeroed, sizeof(image), "zeroed after height 0");
    memcpy(&image, sentinel, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, QW_PIXEL_MAX_DIMENSION + 1u, 1,
                                     QW_PIXEL_GRAY8, 0),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(&image, zeroed, sizeof(image), "zeroed after width limit");
    memcpy(&image, sentinel, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 1, QW_PIXEL_MAX_DIMENSION + 1u,
                                     QW_PIXEL_GRAY8, 0),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(&image, zeroed, sizeof(image), "zeroed after height limit");
    memcpy(&image, sentinel, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 2, 2, (QwPixelFormat)99, 0),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(&image, zeroed, sizeof(image), "zeroed after bad format");
    memcpy(&image, sentinel, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 2, 2, QW_PIXEL_RGBA32, 7),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(&image, zeroed, sizeof(image), "zeroed after small stride");
    CHECK_STATUS(qwpixel_image_alloc(NULL, 2, 2, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);

    /* Default budget: 32768 x 32768 exceeds 20,000,000 pixels. */
    memset(&image, 0, sizeof(image));
    CHECK_STATUS(qwpixel_image_alloc(&image, 32768, 32768, QW_PIXEL_GRAY8, 0),
                 QW_PIXEL_ERR_RESOURCE_LIMIT);
    CHECK(image.pixels == NULL);
    CHECK_EQ(image.size, 0);
    CHECK_STATUS(qwpixel_image_alloc(&image, 5000, 5000, QW_PIXEL_RGB24, 0),
                 QW_PIXEL_ERR_RESOURCE_LIMIT);

    /* Explicit budgets: pixels and bytes. */
    memset(&options, 0, sizeof(options));
    options.max_pixels = 4095;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 64, 64, QW_PIXEL_RGBA32, 0, &options),
        QW_PIXEL_ERR_RESOURCE_LIMIT);
    CHECK(image.pixels == NULL);
    options.max_pixels = 4096;
    options.max_bytes = 16383;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 64, 64, QW_PIXEL_RGBA32, 0, &options),
        QW_PIXEL_ERR_RESOURCE_LIMIT);
    options.max_bytes = 16384;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 64, 64, QW_PIXEL_RGBA32, 0, &options),
        QW_PIXEL_OK);
    CHECK_EQ(image.size, 16384);
    CHECK_EQ(image.stride, 256);
    qwpixel_image_release(&image);
    options.max_pixels = 10000;
    options.max_bytes = 40000;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 100, 100, QW_PIXEL_RGBA32, 0, &options),
        QW_PIXEL_OK);
    CHECK_EQ(image.size, 40000);
    qwpixel_image_release(&image);

    /* A zeroed options struct means defaults. */
    {
        QwPixelOptions zeroed_options;
        memset(&zeroed_options, 0, sizeof(zeroed_options));
        CHECK_STATUS(qwpixel_image_alloc_ex(&image, 8, 8, QW_PIXEL_RGB24, 0,
                                            &zeroed_options),
                     QW_PIXEL_OK);
        CHECK_EQ(image.size, 192);
        qwpixel_image_release(&image);
    }
    options.max_pixels = 0;
    options.max_bytes = 0;
    options.struct_size = 123;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 8, 8, QW_PIXEL_RGB24, 0, &options),
        QW_PIXEL_ERR_INVALID_ARGUMENT);
    options.struct_size = sizeof(options);

    /* Cancellation: polled before allocation and again after allocation. */
    state[0] = 0;
    state[1] = 1;
    options.max_pixels = 0;
    options.max_bytes = 0;
    options.cancel = cancel_after_n_calls;
    options.cancel_context = state;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 8, 8, QW_PIXEL_RGB24, 0, &options),
        QW_PIXEL_ERR_CANCELLED);
    CHECK(image.pixels == NULL);
    CHECK_EQ(state[0], 1);
    state[0] = 0;
    state[1] = 2;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 8, 8, QW_PIXEL_RGB24, 0, &options),
        QW_PIXEL_ERR_CANCELLED);
    CHECK(image.pixels == NULL);
    CHECK_EQ(state[0], 2);
    state[0] = 0;
    state[1] = 3;
    CHECK_STATUS(
        qwpixel_image_alloc_ex(&image, 8, 8, QW_PIXEL_RGB24, 0, &options),
        QW_PIXEL_OK);
    CHECK_EQ(state[0], 2);
    qwpixel_image_release(&image);
}

static void test_convert_luma(void) {
    const uint8_t rgb[] = {
        0,   0,   0,   255, 255, 255, 255, 0,   0,   0,   255, 0,
        0,   0,   255, 128, 128, 128, 1,   1,   1,   10,  20,  30,
        200, 100, 50,  255, 255, 0,
    };
    const uint8_t gray[] = {0,   255, 77,  149, 29,  128,
                            1,   18,  124, 226};
    QwPixelImage src = test_make_image(10, 1, QW_PIXEL_RGB24, 34, rgb, 0xA5);
    QwPixelImage dst;
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 10, 1, QW_PIXEL_GRAY8, 16),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0x5A, dst.size);
    CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
    CHECK_IMAGE(dst, gray, "RGB24 -> GRAY8 luma hand vectors");
    qwpixel_image_release(&src);
    qwpixel_image_release(&dst);
}

static void test_convert_formats(void) {
    QwPixelImage src;
    QwPixelImage dst;
    {
        const uint8_t gray_in[] = {0, 42, 77, 255};
        const uint8_t rgb_out[] = {0,   0,   0,   42,  42,  42,
                                   77,  77,  77,  255, 255, 255};
        const uint8_t rgba_out[] = {0,   0,   0,   255, 42,  42,  42,  255,
                                    77,  77,  77,  255, 255, 255, 255, 255};
        memset(&src, 0, sizeof(src));
        memset(&dst, 0, sizeof(dst));
        src = test_make_image(4, 1, QW_PIXEL_GRAY8, 7, gray_in, 0xA5);
        CHECK_STATUS(qwpixel_image_alloc(&dst, 4, 1, QW_PIXEL_RGB24, 13),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, rgb_out, "GRAY8 -> RGB24 replicate");
        qwpixel_image_release(&dst);
        memset(&dst, 0, sizeof(dst));
        CHECK_STATUS(qwpixel_image_alloc(&dst, 4, 1, QW_PIXEL_RGBA32, 17),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, rgba_out, "GRAY8 -> RGBA32 replicate");
        qwpixel_image_release(&dst);
        memset(&dst, 0, sizeof(dst));
        CHECK_STATUS(
            qwpixel_image_alloc(&dst, 4, 1, QW_PIXEL_RGBA32_PREMUL, 17),
            QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, rgba_out, "GRAY8 -> RGBA32_PREMUL opaque");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&src);
    }
    {
        const uint8_t rgb_in[] = {10,  20,  30,  200, 100, 50,
                                  0,   0,   255, 255, 255, 255};
        const uint8_t rgba_out[] = {10,  20,  30,  255, 200, 100, 50,  255,
                                    0,   0,   255, 255, 255, 255, 255, 255};
        memset(&src, 0, sizeof(src));
        memset(&dst, 0, sizeof(dst));
        src = test_make_image(4, 1, QW_PIXEL_RGB24, 14, rgb_in, 0xA5);
        CHECK_STATUS(qwpixel_image_alloc(&dst, 4, 1, QW_PIXEL_RGBA32, 20),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, rgba_out, "RGB24 -> RGBA32 alpha 255");
        qwpixel_image_release(&dst);
        memset(&dst, 0, sizeof(dst));
        CHECK_STATUS(
            qwpixel_image_alloc(&dst, 4, 1, QW_PIXEL_RGBA32_PREMUL, 20),
            QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, rgba_out, "RGB24 -> RGBA32_PREMUL alpha 255");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&src);
    }
    {
        const uint8_t straight_in[] = {
            255, 0,   0,   255, 255, 0,   0,   128, 200, 100, 50,  128,
            10,  20,  30,  1,   255, 255, 255, 0,   7,   128, 255, 200,
        };
        const uint8_t premul_out[] = {
            255, 0,   0,   255, 128, 0,   0,   128, 100, 50,  25,  128,
            0,   0,   0,   1,   0,   0,   0,   0,   5,   100, 200, 200,
        };
        memset(&src, 0, sizeof(src));
        memset(&dst, 0, sizeof(dst));
        src = test_make_image(6, 1, QW_PIXEL_RGBA32, 28, straight_in, 0xA5);
        CHECK_STATUS(
            qwpixel_image_alloc(&dst, 6, 1, QW_PIXEL_RGBA32_PREMUL, 30),
            QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, premul_out, "RGBA32 -> RGBA32_PREMUL hand vectors");
        qwpixel_image_release(&dst);
        memset(&dst, 0, sizeof(dst));
        CHECK_STATUS(qwpixel_image_alloc(&dst, 6, 1, QW_PIXEL_RGBA32_PREMUL, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_premultiply(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, premul_out, "qwpixel_premultiply hand vectors");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&src);
    }
    {
        const uint8_t premul_in[] = {
            128, 64,  32,  128, 100, 50,  25,  128, 64,  0,   0,   128,
            1,   1,   1,   255, 255, 255, 255, 1,   0,   128, 64,  128,
            200, 0,   0,   100, 0,   0,   0,   0,
        };
        const uint8_t straight_out[] = {
            255, 128, 64,  128, 199, 100, 50,  128, 128, 0,   0,   128,
            1,   1,   1,   255, 255, 255, 255, 1,   0,   255, 128, 128,
            255, 0,   0,   100, 0,   0,   0,   0,
        };
        memset(&src, 0, sizeof(src));
        memset(&dst, 0, sizeof(dst));
        src = test_make_image(8, 1, QW_PIXEL_RGBA32_PREMUL, 36, premul_in,
                              0xA5);
        CHECK_STATUS(qwpixel_image_alloc(&dst, 8, 1, QW_PIXEL_RGBA32, 40),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, straight_out,
                    "RGBA32_PREMUL -> RGBA32 hand vectors");
        qwpixel_image_release(&dst);
        memset(&dst, 0, sizeof(dst));
        CHECK_STATUS(qwpixel_image_alloc(&dst, 8, 1, QW_PIXEL_RGBA32, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_unpremultiply(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, straight_out, "qwpixel_unpremultiply hand vectors");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&src);
    }
    /* Same-format copies preserve semi-transparent bytes exactly and
     * re-stride; padding of the destination is zeroed. */
    {
        const uint8_t rgba_in[] = {
            10, 20,  30,  128, 200, 100, 50,  0,   7,   128, 255, 200,
            1,  2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,
        };
        const uint8_t premul_in[] = {
            5,  10, 15, 128, 0,   0,   0,   0,   6,   100, 200, 200,
            1,  2,  3,  4,   5,   6,   7,   8,   9,   10,  11,  12,
        };
        memset(&src, 0, sizeof(src));
        memset(&dst, 0, sizeof(dst));
        src = test_make_image(3, 2, QW_PIXEL_RGBA32, 16, rgba_in, 0xA5);
        CHECK_STATUS(qwpixel_image_alloc(&dst, 3, 2, QW_PIXEL_RGBA32, 20),
                     QW_PIXEL_OK);
        memset(dst.pixels, 0x5A, dst.size);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, rgba_in, "RGBA32 same-format re-stride copy");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&src);

        memset(&src, 0, sizeof(src));
        memset(&dst, 0, sizeof(dst));
        src = test_make_image(3, 2, QW_PIXEL_RGBA32_PREMUL, 16, premul_in,
                              0xA5);
        CHECK_STATUS(
            qwpixel_image_alloc(&dst, 3, 2, QW_PIXEL_RGBA32_PREMUL, 20),
            QW_PIXEL_OK);
        memset(dst.pixels, 0x5A, dst.size);
        CHECK_STATUS(qwpixel_convert(&src, &dst), QW_PIXEL_OK);
        CHECK_IMAGE(dst, premul_in, "RGBA32_PREMUL same-format re-stride");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&src);
    }
    /* Lossless round trips that are explicitly in the contract. */
    {
        const uint8_t gray_vals[] = {0, 1, 77, 128, 254, 255};
        QwPixelImage g;
        QwPixelImage rgb;
        QwPixelImage back;
        memset(&g, 0, sizeof(g));
        memset(&rgb, 0, sizeof(rgb));
        memset(&back, 0, sizeof(back));
        g = test_make_image(6, 1, QW_PIXEL_GRAY8, 0, gray_vals, 0);
        CHECK_STATUS(qwpixel_image_alloc(&rgb, 6, 1, QW_PIXEL_RGB24, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_image_alloc(&back, 6, 1, QW_PIXEL_GRAY8, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&g, &rgb), QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&rgb, &back), QW_PIXEL_OK);
        CHECK_IMAGE(back, gray_vals, "GRAY8 -> RGB24 -> GRAY8 lossless");
        qwpixel_image_release(&g);
        qwpixel_image_release(&rgb);
        qwpixel_image_release(&back);
    }
    {
        const uint8_t rgb_in[] = {10, 20, 30, 200, 100, 50, 0, 0, 255,
                                  255, 255, 255, 7, 8, 9};
        QwPixelImage rgb;
        QwPixelImage rgba;
        QwPixelImage premul;
        QwPixelImage back;
        memset(&rgb, 0, sizeof(rgb));
        memset(&rgba, 0, sizeof(rgba));
        memset(&premul, 0, sizeof(premul));
        memset(&back, 0, sizeof(back));
        rgb = test_make_image(5, 1, QW_PIXEL_RGB24, 0, rgb_in, 0);
        CHECK_STATUS(qwpixel_image_alloc(&rgba, 5, 1, QW_PIXEL_RGBA32, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_image_alloc(&premul, 5, 1,
                                         QW_PIXEL_RGBA32_PREMUL, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_image_alloc(&back, 5, 1, QW_PIXEL_RGB24, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&rgb, &rgba), QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&rgb, &premul), QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&rgba, &back), QW_PIXEL_OK);
        CHECK_IMAGE(back, rgb_in, "RGB24 -> RGBA32(255) -> RGB24 lossless");
        qwpixel_image_release(&back);
        memset(&back, 0, sizeof(back));
        CHECK_STATUS(qwpixel_image_alloc(&back, 5, 1, QW_PIXEL_RGB24, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&premul, &back), QW_PIXEL_OK);
        CHECK_IMAGE(back, rgb_in,
                    "RGB24 -> RGBA32_PREMUL(255) -> RGB24 lossless");
        qwpixel_image_release(&rgb);
        qwpixel_image_release(&rgba);
        qwpixel_image_release(&premul);
        qwpixel_image_release(&back);
    }
    {
        const uint8_t opaque_rgba[] = {10,  20,  30,  255, 200, 100, 50, 255,
                                       0,   0,   255, 255, 7,   128, 255, 255};
        QwPixelImage rgba;
        QwPixelImage premul;
        QwPixelImage back;
        memset(&rgba, 0, sizeof(rgba));
        memset(&premul, 0, sizeof(premul));
        memset(&back, 0, sizeof(back));
        rgba = test_make_image(4, 1, QW_PIXEL_RGBA32, 0, opaque_rgba, 0);
        CHECK_STATUS(qwpixel_image_alloc(&premul, 4, 1,
                                         QW_PIXEL_RGBA32_PREMUL, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_image_alloc(&back, 4, 1, QW_PIXEL_RGBA32, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&rgba, &premul), QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_convert(&premul, &back), QW_PIXEL_OK);
        CHECK_IMAGE(back, opaque_rgba,
                    "RGBA32(255) -> RGBA32_PREMUL -> RGBA32 lossless");
        qwpixel_image_release(&rgba);
        qwpixel_image_release(&premul);
        qwpixel_image_release(&back);
    }
}

static void test_convert_errors(void) {
    const uint8_t rgba_in[] = {10, 20, 30, 128, 40, 50, 60, 200};
    const uint8_t rgb_in[] = {1, 2, 3, 4, 5, 6};
    QwPixelImage rgba;
    QwPixelImage premul;
    QwPixelImage rgb;
    QwPixelImage dst;
    uint8_t before[64];

    memset(&rgba, 0, sizeof(rgba));
    memset(&premul, 0, sizeof(premul));
    memset(&rgb, 0, sizeof(rgb));
    memset(&dst, 0, sizeof(dst));
    rgba = test_make_image(2, 1, QW_PIXEL_RGBA32, 0, rgba_in, 0);
    rgb = test_make_image(2, 1, QW_PIXEL_RGB24, 0, rgb_in, 0);
    CHECK_STATUS(qwpixel_image_alloc(&premul, 2, 1, QW_PIXEL_RGBA32_PREMUL, 0),
                 QW_PIXEL_OK);
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 1, QW_PIXEL_RGB24, 0),
                 QW_PIXEL_OK);

    /* Converting alpha to non-alpha is rejected and leaves dst untouched. */
    memset(dst.pixels, 0xCC, dst.size);
    memcpy(before, dst.pixels, dst.size);
    CHECK_STATUS(qwpixel_convert(&rgba, &dst), QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_BYTES(dst.pixels, before, dst.size, "dst untouched on UNSUPPORTED");
    CHECK_STATUS(qwpixel_convert(&premul, &dst), QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_BYTES(dst.pixels, before, dst.size, "dst untouched on UNSUPPORTED");
    qwpixel_image_release(&dst);
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 1, QW_PIXEL_GRAY8, 0),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0xCC, dst.size);
    memcpy(before, dst.pixels, dst.size);
    CHECK_STATUS(qwpixel_convert(&rgba, &dst), QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_BYTES(dst.pixels, before, dst.size, "GRAY8 dst untouched");

    /* Wrong premultiply / unpremultiply formats. */
    CHECK_STATUS(qwpixel_premultiply(&rgb, &premul),
                 QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_STATUS(qwpixel_premultiply(&rgba, &rgba),
                 QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_STATUS(qwpixel_unpremultiply(&rgba, &premul),
                 QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_STATUS(qwpixel_unpremultiply(&premul, &premul),
                 QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_STATUS(qwpixel_premultiply(NULL, &dst),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_unpremultiply(&premul, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_premultiply(&rgba, &premul), QW_PIXEL_OK);

    /* Dimension mismatch. */
    qwpixel_image_release(&dst);
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 1, 1, QW_PIXEL_RGBA32_PREMUL, 0),
                 QW_PIXEL_OK);
    CHECK_STATUS(qwpixel_convert(&rgba, &dst),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_premultiply(&rgba, &dst),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_image_release(&dst);

    /* Overlap: same buffer presented as source and destination. */
    {
        QwPixelImage alias;
        memset(&alias, 0, sizeof(alias));
        alias.pixels = rgba.pixels;
        alias.size = rgba.size;
        alias.stride = rgba.stride;
        alias.width = rgba.width;
        alias.height = rgba.height;
        alias.format = QW_PIXEL_RGBA32_PREMUL;
        CHECK_STATUS(qwpixel_premultiply(&rgba, &alias),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        alias.format = QW_PIXEL_RGBA32;
        CHECK_STATUS(qwpixel_convert(&rgba, &alias),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
    }
    /* Invalid source image. */
    {
        QwPixelImage bad;
        memcpy(&bad, &rgba, sizeof(bad));
        bad.size = rgba.size - 1u;
        CHECK_STATUS(qwpixel_convert(&bad, &premul),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
    }
    qwpixel_image_release(&rgba);
    qwpixel_image_release(&premul);
    qwpixel_image_release(&rgb);
}

static void test_premultiply_error(void) {
    QwPixelImage straight;
    QwPixelImage premul;
    QwPixelImage roundtrip;
    uint8_t *pp;
    uint8_t *rp;
    int per_alpha_max[256];
    int diff_pairs = 0;
    int max_error = 0;
    double max_premul_error = 0.0;
    double max_unpremul_error = 0.0;
    uint32_t c;
    uint32_t a;
    memset(&straight, 0, sizeof(straight));
    memset(&premul, 0, sizeof(premul));
    memset(&roundtrip, 0, sizeof(roundtrip));
    memset(per_alpha_max, 0, sizeof(per_alpha_max));
    CHECK_STATUS(qwpixel_image_alloc(&straight, 256, 256, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    CHECK_STATUS(
        qwpixel_image_alloc(&premul, 256, 256, QW_PIXEL_RGBA32_PREMUL, 0),
        QW_PIXEL_OK);
    CHECK_STATUS(
        qwpixel_image_alloc(&roundtrip, 256, 256, QW_PIXEL_RGBA32, 0),
        QW_PIXEL_OK);
    for (a = 0; a < 256u; ++a) {
        for (c = 0; c < 256u; ++c) {
            uint8_t *px = test_pixel(&straight, c, a);
            px[0] = (uint8_t)c;
            px[1] = (uint8_t)c;
            px[2] = (uint8_t)c;
            px[3] = (uint8_t)a;
        }
    }
    CHECK_STATUS(qwpixel_premultiply(&straight, &premul), QW_PIXEL_OK);
    CHECK_STATUS(qwpixel_unpremultiply(&premul, &roundtrip), QW_PIXEL_OK);
    pp = premul.pixels;
    rp = roundtrip.pixels;
    for (a = 0; a < 256u; ++a) {
        for (c = 0; c < 256u; ++c) {
            size_t off = ((size_t)a * 256u + c) * 4u;
            uint32_t expect_p = (c * a + 127u) / 255u;
            uint32_t un;
            double premul_err;
            uint32_t expect_un;
            CHECK_EQ(pp[off + 0u], expect_p);
            CHECK_EQ(pp[off + 1u], expect_p);
            CHECK_EQ(pp[off + 2u], expect_p);
            CHECK_EQ(pp[off + 3u], a);
            CHECK(pp[off + 0u] <= pp[off + 3u]);
            premul_err = (double)pp[off] - (double)(c * a) / 255.0;
            if (premul_err < 0.0) {
                premul_err = -premul_err;
            }
            if (premul_err > max_premul_error) {
                max_premul_error = premul_err;
            }
            expect_un = a == 0u
                            ? 0u
                            : (pp[off + 0u] * 255u + a / 2u) / a;
            if (expect_un > 255u) {
                expect_un = 255u;
            }
            un = rp[off + 0u];
            CHECK_EQ(un, expect_un);
            CHECK_EQ(rp[off + 3u], a);
            if (a > 0u) {
                double un_err =
                    (double)un - (double)pp[off + 0u] * 255.0 / (double)a;
                if (un_err < 0.0) {
                    un_err = -un_err;
                }
                if (un_err > max_unpremul_error) {
                    max_unpremul_error = un_err;
                }
            }
            if (un != c) {
                ++diff_pairs;
                {
                    int err = (int)(un > c ? un - c : c - un);
                    if (err > max_error) {
                        max_error = err;
                    }
                    if (err > per_alpha_max[a]) {
                        per_alpha_max[a] = err;
                    }
                }
            }
        }
    }
    CHECK(max_premul_error < 0.5);
    CHECK(max_premul_error > 0.49);
    CHECK(max_unpremul_error <= 0.5 + 1e-9);
    CHECK_EQ(diff_pairs, 32640);
    CHECK_EQ(max_error, 255);
    CHECK_EQ(per_alpha_max[0], 255);
    CHECK_EQ(per_alpha_max[1], 127);
    CHECK_EQ(per_alpha_max[2], 64);
    CHECK_EQ(per_alpha_max[4], 32);
    CHECK_EQ(per_alpha_max[8], 16);
    CHECK_EQ(per_alpha_max[16], 8);
    CHECK_EQ(per_alpha_max[32], 4);
    CHECK_EQ(per_alpha_max[64], 2);
    CHECK_EQ(per_alpha_max[128], 1);
    CHECK_EQ(per_alpha_max[254], 1);
    CHECK_EQ(per_alpha_max[255], 0);
    /* The documented closed form ceil((255-A)/(2A)) holds for every A>=1. */
    for (a = 1; a < 256u; ++a) {
        uint32_t num = 255u - a;
        uint32_t den = 2u * a;
        int expect = (int)((num + den - 1u) / den);
        CHECK_EQ(per_alpha_max[a], expect);
    }
    qwpixel_image_release(&straight);
    qwpixel_image_release(&premul);
    qwpixel_image_release(&roundtrip);
}

static void test_crop_stride(void) {
    const uint8_t rgb_in[] = {
        1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12,
        13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24,
        25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36,
    };
    const uint8_t crop_out[] = {16, 17, 18, 19, 20, 21, 28, 29, 30, 31, 32, 33};
    QwPixelImage src = test_make_image(4, 3, QW_PIXEL_RGB24, 16, rgb_in, 0xA5);
    QwPixelImage dst;
    uint8_t guard[64];

    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGB24, 9),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0x5A, dst.size);
    CHECK_STATUS(qwpixel_crop(&src, &dst, 1, 1, 2, 2), QW_PIXEL_OK);
    CHECK_IMAGE(dst, crop_out, "crop 4x3 RGB24 (1,1,2,2) with strides");

    /* Negative crop cases: destination must stay untouched. */
    memset(dst.pixels, 0xCC, dst.size);
    memcpy(guard, dst.pixels, dst.size);
    CHECK_STATUS(qwpixel_crop(&src, &dst, 3, 1, 2, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "crop out of range x");
    CHECK_STATUS(qwpixel_crop(&src, &dst, -1, 0, 2, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "crop negative x");
    CHECK_STATUS(qwpixel_crop(&src, &dst, 0, 2, 2, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "crop out of range y");
    CHECK_STATUS(qwpixel_crop(&src, &dst, 0, 0, 2, 1),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "crop size mismatch");
    CHECK_STATUS(qwpixel_crop(&src, &dst, 0, 0, 0, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_crop(&src, NULL, 0, 0, 2, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_crop(&src, &src, 0, 0, 2, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_image_release(&dst);

    /* Crop with a format mismatch. */
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    CHECK_STATUS(qwpixel_crop(&src, &dst, 0, 0, 2, 2),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);

    /* Re-stride conversion keeps active bytes and zeroes new padding. */
    {
        const uint8_t gray_in[] = {1, 2, 3, 4, 5, 6};
        const uint8_t gray_out[] = {1, 2, 3, 4, 5, 6};
        QwPixelImage g;
        QwPixelImage out;
        memset(&g, 0, sizeof(g));
        memset(&out, 0, sizeof(out));
        g = test_make_image(3, 2, QW_PIXEL_GRAY8, 5, gray_in, 0xA5);
        CHECK_STATUS(qwpixel_image_alloc(&out, 3, 2, QW_PIXEL_GRAY8, 9),
                     QW_PIXEL_OK);
        memset(out.pixels, 0x5A, out.size);
        CHECK_STATUS(qwpixel_convert(&g, &out), QW_PIXEL_OK);
        CHECK_IMAGE(out, gray_out, "GRAY8 re-stride 5 -> 9");
        qwpixel_image_release(&g);
        qwpixel_image_release(&out);
    }
}

static void test_pack_unpack(void) {
    const uint8_t rgba_in[] = {
        1, 2, 3, 4, 5, 6, 7, 8,
        9, 10, 11, 12, 13, 14, 15, 16,
    };
    const uint8_t r_plane[] = {1, 5, 0, 0, 9, 13, 0, 0};
    const uint8_t g_plane[] = {2, 6, 0, 0, 10, 14, 0, 0};
    const uint8_t b_plane[] = {3, 7, 0, 0, 11, 15, 0, 0};
    const uint8_t a_plane[] = {4, 8, 0, 0, 12, 16, 0, 0};
    const uint8_t expected[4][8] = {
        {1, 5, 0, 0, 9, 13, 0, 0},
        {2, 6, 0, 0, 10, 14, 0, 0},
        {3, 7, 0, 0, 11, 15, 0, 0},
        {4, 8, 0, 0, 12, 16, 0, 0},
    };
    QwPixelImage src = test_make_image(2, 2, QW_PIXEL_RGBA32, 12, rgba_in,
                                       0xA5);
    uint8_t storage[4][8];
    QwPixelPlane planes[4];
    QwPixelImage dst;
    size_t i;

    for (i = 0; i < 4u; ++i) {
        memset(storage[i], 0x5A, sizeof(storage[i]));
        planes[i].data = storage[i];
        planes[i].stride = 4;
        planes[i].size = 8;
    }
    CHECK_STATUS(qwpixel_unpack(&src, planes, 4), QW_PIXEL_OK);
    CHECK_BYTES(storage[0], expected[0], 8, "unpack R plane");
    CHECK_BYTES(storage[1], expected[1], 8, "unpack G plane");
    CHECK_BYTES(storage[2], expected[2], 8, "unpack B plane");
    CHECK_BYTES(storage[3], expected[3], 8, "unpack A plane");
    /* The hand-vector planes are embedded as literals above; make sure the
     * literal tables agree with the storage checks. */
    CHECK_BYTES(r_plane, expected[0], 8, "R literal");
    CHECK_BYTES(g_plane, expected[1], 8, "G literal");
    CHECK_BYTES(b_plane, expected[2], 8, "B literal");
    CHECK_BYTES(a_plane, expected[3], 8, "A literal");

    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGBA32, 12),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0x5A, dst.size);
    CHECK_STATUS(qwpixel_pack(planes, 4, &dst), QW_PIXEL_OK);
    CHECK_IMAGE(dst, rgba_in, "pack RGBA32 planes with zeroed padding");
    qwpixel_image_release(&dst);

    /* Plane-count and plane-layout errors. */
    CHECK_STATUS(qwpixel_unpack(&src, planes, 3),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_unpack(&src, NULL, 4),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_unpack(&src, planes, 4), QW_PIXEL_OK);
    {
        uint8_t bad_storage[8];
        QwPixelPlane bad_planes[4];
        memset(bad_storage, 0, sizeof(bad_storage));
        for (i = 0; i < 4u; ++i) {
            bad_planes[i] = planes[i];
        }
        bad_planes[2].data = bad_storage;
        bad_planes[2].stride = 1; /* < width (2) */
        bad_planes[2].size = 2;
        CHECK_STATUS(qwpixel_unpack(&src, bad_planes, 4),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        bad_planes[2].stride = 4;
        bad_planes[2].size = 7;
        CHECK_STATUS(qwpixel_unpack(&src, bad_planes, 4),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        bad_planes[2].size = 8;
        bad_planes[2].data = NULL;
        CHECK_STATUS(qwpixel_unpack(&src, bad_planes, 4),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        bad_planes[2].data = bad_storage;
        bad_planes[2].size = 8;
        bad_planes[2].stride = 4;
        CHECK_STATUS(qwpixel_unpack(&src, bad_planes, 4), QW_PIXEL_OK);
        /* Overlapping planes are rejected. */
        bad_planes[3].data = bad_storage;
        CHECK_STATUS(qwpixel_unpack(&src, bad_planes, 4),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
    }
    /* Overlap with the source image. */
    {
        const uint8_t rgb_in[] = {1, 2, 3, 4, 5, 6};
        QwPixelImage rgb = test_make_image(2, 1, QW_PIXEL_RGB24, 0, rgb_in, 0);
        QwPixelPlane p[3];
        uint8_t *overlap = rgb.pixels;
        memset(p, 0, sizeof(p));
        for (i = 0; i < 3u; ++i) {
            p[i].data = overlap;
            p[i].stride = 2;
            p[i].size = 2;
        }
        CHECK_STATUS(qwpixel_unpack(&rgb, p, 3),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        qwpixel_image_release(&rgb);
    }
    /* GRAY8 has one plane; RGB24 has three. */
    {
        const uint8_t gray_in[] = {9, 8, 7, 6};
        const uint8_t gray_plane[] = {9, 8, 7, 6};
        QwPixelImage g = test_make_image(2, 2, QW_PIXEL_GRAY8, 3, gray_in, 0);
        uint8_t buf[4];
        QwPixelPlane p;
        p.data = buf;
        p.stride = 2;
        p.size = 4;
        memset(buf, 0x5A, sizeof(buf));
        CHECK_STATUS(qwpixel_unpack(&g, &p, 1), QW_PIXEL_OK);
        CHECK_BYTES(buf, gray_plane, 4, "unpack GRAY8");
        CHECK_STATUS(qwpixel_unpack(&g, &p, 2),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        qwpixel_image_release(&g);
    }
    /* Pack into GRAY8/RGB24 with exact hand bytes. */
    {
        const uint8_t rgb_in[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,
                                  10, 11, 12, 13, 14, 15, 16, 17, 18};
        const uint8_t plane_r[] = {1, 4, 7, 0, 10, 13, 16, 0};
        const uint8_t plane_g[] = {2, 5, 8, 0, 11, 14, 17, 0};
        const uint8_t plane_b[] = {3, 6, 9, 0, 12, 15, 18, 0};
        QwPixelPlane p[3];
        QwPixelImage packed;
        memset(&packed, 0, sizeof(packed));
        p[0].data = (uint8_t *)plane_r;
        p[0].stride = 4;
        p[0].size = 8;
        p[1].data = (uint8_t *)plane_g;
        p[1].stride = 4;
        p[1].size = 8;
        p[2].data = (uint8_t *)plane_b;
        p[2].stride = 4;
        p[2].size = 8;
        CHECK_STATUS(qwpixel_image_alloc(&packed, 3, 2, QW_PIXEL_RGB24, 11),
                     QW_PIXEL_OK);
        memset(packed.pixels, 0x5A, packed.size);
        CHECK_STATUS(qwpixel_pack(p, 3, &packed), QW_PIXEL_OK);
        CHECK_IMAGE(packed, rgb_in, "pack RGB24 planes with strides");
        CHECK_STATUS(qwpixel_pack(p, 2, &packed),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
        qwpixel_image_release(&packed);
    }
    qwpixel_image_release(&src);
}

static void test_composite_basics(void) {
    /* Core hand vectors live in composite_test.c; this checks the obvious
     * ownership/error paths shared with the core. */
    QwPixelImage dst;
    QwPixelImage src;
    uint8_t guard[16];
    memset(&dst, 0, sizeof(dst));
    memset(&src, 0, sizeof(src));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 1, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    dst.pixels[0] = 10;
    dst.pixels[1] = 20;
    dst.pixels[2] = 30;
    dst.pixels[3] = 40;
    dst.pixels[4] = 50;
    dst.pixels[5] = 60;
    dst.pixels[6] = 70;
    dst.pixels[7] = 80;
    memcpy(guard, dst.pixels, 8);
    CHECK_STATUS(qwpixel_composite(&dst, &dst, 0, 0, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(dst.pixels, guard, 8, "composite src==dst untouched");
    CHECK_STATUS(qwpixel_composite(NULL, &src, 0, 0, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_composite(&dst, NULL, 0, 0, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);
}

int main(void) {
    test_metadata();
    test_layout();
    test_alloc();
    test_convert_luma();
    test_convert_formats();
    test_convert_errors();
    test_premultiply_error();
    test_crop_stride();
    test_pack_unpack();
    test_composite_basics();
    return test_finish("quirewise_pixel_test");
}
