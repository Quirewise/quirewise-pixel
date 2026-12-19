/* quirewise-pixel: alpha compositing tests.
 *
 * Expected bytes are the hand-computed vectors documented in the
 * accompanying test vectors.  Public header only. */

#include "test_support.h"

#include <limits.h>

static void comp_1x1(const uint8_t *src_bytes, QwPixelFormat src_format,
                     const uint8_t *dst_bytes, QwPixelFormat dst_format,
                     uint8_t opacity, const uint8_t *expected,
                     const char *label) {
    QwPixelImage src;
    QwPixelImage dst;
    QwPixelCompositeOptions options;
    size_t ch = test_channels(dst_format);
    size_t stride = ch + 4u;
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    src = test_make_image(1, 1, src_format, 0, src_bytes, 0);
    if (qwpixel_image_alloc(&dst, 1, 1, dst_format, stride) != QW_PIXEL_OK) {
        fprintf(stderr, "comp_1x1: allocation failed\n");
        exit(2);
    }
    memset(dst.pixels, 0x5A, dst.size);
    memcpy(dst.pixels, dst_bytes, ch);
    qwpixel_composite_options_init(&options);
    options.opacity = opacity;
    CHECK_STATUS(qwpixel_composite(&dst, &src, 0, 0, &options), QW_PIXEL_OK);
    CHECK_BYTES(dst.pixels, expected, ch, label);
    CHECK(test_padding_is_zero(&dst));
    qwpixel_image_release(&src);
    qwpixel_image_release(&dst);
}

static void test_hand_vectors(void) {
    const uint8_t e1[] = {255, 0, 0, 255};
    const uint8_t e2[] = {128, 0, 127, 255};
    const uint8_t e3[] = {0, 170, 85, 192};
    const uint8_t e5[] = {10, 20, 30, 128};
    const uint8_t e8[] = {178};
    const uint8_t e9[] = {128, 0, 127};
    const uint8_t e10[] = {10, 20, 30, 255};
    const uint8_t e11[] = {100, 100, 100, 255};
    const uint8_t e12[] = {0, 0, 0, 255};

    comp_1x1((const uint8_t[]){255, 0, 0, 255}, QW_PIXEL_RGBA32,
             (const uint8_t[]){0, 0, 255, 255}, QW_PIXEL_RGBA32, 255, e1,
             "hand 1: opaque red over opaque blue");
    comp_1x1((const uint8_t[]){255, 0, 0, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){0, 0, 255, 255}, QW_PIXEL_RGBA32, 255, e2,
             "hand 2: semi red over opaque blue");
    comp_1x1((const uint8_t[]){0, 255, 0, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){0, 0, 255, 128}, QW_PIXEL_RGBA32, 255, e3,
             "hand 3: semi green over semi blue");
    comp_1x1((const uint8_t[]){255, 0, 0, 255}, QW_PIXEL_RGBA32,
             (const uint8_t[]){0, 0, 255, 255}, QW_PIXEL_RGBA32, 128, e2,
             "hand 4: opaque red at opacity 128 over opaque blue");
    comp_1x1((const uint8_t[]){10, 20, 30, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){200, 100, 50, 0}, QW_PIXEL_RGBA32, 255, e5,
             "hand 5: semi source over transparent destination");
    comp_1x1((const uint8_t[]){255, 255, 255, 0}, QW_PIXEL_RGBA32,
             (const uint8_t[]){10, 20, 30, 128}, QW_PIXEL_RGBA32, 255, e5,
             "hand 6: transparent source leaves destination unchanged");
    comp_1x1((const uint8_t[]){255, 0, 0, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){100, 50, 25, 128}, QW_PIXEL_RGBA32_PREMUL, 255,
             (const uint8_t[]){178, 25, 12, 192},
             "hand 7: semi red over premultiplied destination");
    comp_1x1((const uint8_t[]){255, 255, 255, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){100}, QW_PIXEL_GRAY8, 255, e8,
             "hand 8: semi white over gray 100");
    comp_1x1((const uint8_t[]){255, 0, 0, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){0, 0, 255}, QW_PIXEL_RGB24, 255, e9,
             "hand 9: semi red over RGB blue");
    comp_1x1((const uint8_t[]){10, 20, 30}, QW_PIXEL_RGB24,
             (const uint8_t[]){100, 50, 25, 128}, QW_PIXEL_RGBA32_PREMUL, 255,
             e10, "hand 10: opaque RGB over premultiplied destination");
    comp_1x1((const uint8_t[]){100}, QW_PIXEL_GRAY8,
             (const uint8_t[]){10, 20, 30, 255}, QW_PIXEL_RGBA32, 255, e11,
             "hand 11: gray source over RGBA destination");
    comp_1x1((const uint8_t[]){0, 0, 0, 255}, QW_PIXEL_RGBA32,
             (const uint8_t[]){10, 20, 30, 128}, QW_PIXEL_RGBA32, 255, e12,
             "hand 12: opaque black over semi destination");
    comp_1x1((const uint8_t[]){255, 255, 255, 255}, QW_PIXEL_RGBA32,
             (const uint8_t[]){0, 0, 0, 255}, QW_PIXEL_RGBA32, 1,
             (const uint8_t[]){1, 1, 1, 255},
             "hand 13: opaque white at opacity 1 over opaque black");
    comp_1x1((const uint8_t[]){255, 0, 0, 128}, QW_PIXEL_RGBA32,
             (const uint8_t[]){200, 100, 50, 0}, QW_PIXEL_RGBA32, 255,
             (const uint8_t[]){255, 0, 0, 128},
             "hand 14: semi source over transparent dst keeps source");
    comp_1x1((const uint8_t[]){100, 50, 25, 128}, QW_PIXEL_RGBA32_PREMUL,
             (const uint8_t[]){0, 0, 255, 255}, QW_PIXEL_RGBA32, 255,
             (const uint8_t[]){100, 50, 152, 255},
             "hand 15: premultiplied source over opaque blue");
    comp_1x1((const uint8_t[]){100}, QW_PIXEL_GRAY8,
             (const uint8_t[]){10, 20, 30}, QW_PIXEL_RGB24, 255,
             (const uint8_t[]){100, 100, 100},
             "hand 16: opaque gray source over RGB destination");
}

static void test_opacity_defaults_and_errors(void) {
    QwPixelImage src;
    QwPixelImage dst;
    QwPixelCompositeOptions options;
    uint8_t guard[64];
    const uint8_t expect_default[8] = {255, 0, 0, 255, 0, 0, 0, 0};
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    src = test_make_image(1, 1, QW_PIXEL_RGBA32, 0,
                          (const uint8_t[]){255, 0, 0, 255}, 0);
    CHECK_STATUS(qwpixel_image_alloc(&dst, 1, 1, QW_PIXEL_RGBA32, 8),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0x5A, dst.size);
    memcpy(dst.pixels, (const uint8_t[]){0, 0, 255, 255}, 4);

    /* NULL options: default opacity 255. */
    CHECK_STATUS(qwpixel_composite(&dst, &src, 0, 0, NULL), QW_PIXEL_OK);
    CHECK_BYTES(dst.pixels, expect_default, 8,
                "NULL options composite + zero padding");

    /* Zeroed options: opacity 0 selects default 255. */
    memset(dst.pixels, 0x5A, dst.size);
    memcpy(dst.pixels, (const uint8_t[]){0, 0, 255, 255}, 4);
    memset(&options, 0, sizeof(options));
    CHECK_STATUS(qwpixel_composite(&dst, &src, 0, 0, &options), QW_PIXEL_OK);
    CHECK_BYTES(dst.pixels, expect_default, 8,
                "zeroed options composite (opacity default 255)");

    /* Invalid options struct_size. */
    memset(dst.pixels, 0x5A, dst.size);
    memcpy(dst.pixels, (const uint8_t[]){0, 0, 255, 255}, 4);
    memcpy(guard, dst.pixels, dst.size);
    options.struct_size = 9;
    CHECK_STATUS(qwpixel_composite(&dst, &src, 0, 0, &options),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "bad struct_size untouched");

    /* Overlap and NULL arguments. */
    CHECK_STATUS(qwpixel_composite(&src, &src, 0, 0, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_composite(NULL, &src, 0, 0, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_composite(&dst, NULL, 0, 0, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_image_release(&src);
    qwpixel_image_release(&dst);
}

static void test_clipping_and_padding(void) {
    const uint8_t src_bytes[12] = {100, 0,   0,   0,   100, 0,
                                   0,   0,   100, 100, 100, 100};
    const uint8_t start_dst[27] = {
        10, 20, 30, 10, 20, 30, 10, 20, 30,
        10, 20, 30, 10, 20, 30, 10, 20, 30,
        10, 20, 30, 10, 20, 30, 10, 20, 30,
    };
    const uint8_t expect_neg[27] = {
        100, 100, 100, 10, 20, 30, 10, 20, 30,
        10,  20,  30,  10, 20, 30, 10, 20, 30,
        10,  20,  30,  10, 20, 30, 10, 20, 30,
    };
    const uint8_t expect_pos[27] = {
        10, 20, 30, 10, 20, 30, 10, 20, 30,
        10, 20, 30, 10, 20, 30, 100, 0, 0,
        10, 20, 30, 10, 20, 30, 0, 0, 100,
    };
    QwPixelImage src;
    QwPixelImage dst;
    int i;

    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    src = test_make_image(2, 2, QW_PIXEL_RGB24, 8, src_bytes, 0xA5);
    CHECK_STATUS(qwpixel_image_alloc(&dst, 3, 3, QW_PIXEL_RGB24, 15),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0x5A, dst.size);
    for (i = 0; i < 3; ++i) {
        memcpy(dst.pixels + i * 15, start_dst + i * 9, 9);
    }
    CHECK_STATUS(qwpixel_composite(&dst, &src, -1, -1, NULL), QW_PIXEL_OK);
    CHECK(test_active_equals(&dst, expect_neg));
    CHECK(test_padding_is_zero(&dst));

    memset(dst.pixels, 0x5A, dst.size);
    for (i = 0; i < 3; ++i) {
        memcpy(dst.pixels + i * 15, start_dst + i * 9, 9);
    }
    CHECK_STATUS(qwpixel_composite(&dst, &src, 2, 1, NULL), QW_PIXEL_OK);
    CHECK(test_active_equals(&dst, expect_pos));
    CHECK(test_padding_is_zero(&dst));

    /* Completely outside: destination active pixels unchanged, padding
     * zeroed, success reported. */
    memset(dst.pixels, 0x5A, dst.size);
    for (i = 0; i < 3; ++i) {
        memcpy(dst.pixels + i * 15, start_dst + i * 9, 9);
    }
    CHECK_STATUS(qwpixel_composite(&dst, &src, 100, 100, NULL), QW_PIXEL_OK);
    CHECK(test_active_equals(&dst, start_dst));
    CHECK(test_padding_is_zero(&dst));
    /* Extreme offsets must not overflow. */
    memset(dst.pixels, 0x5A, dst.size);
    for (i = 0; i < 3; ++i) {
        memcpy(dst.pixels + i * 15, start_dst + i * 9, 9);
    }
    CHECK_STATUS(qwpixel_composite(&dst, &src, INT32_MIN, INT32_MIN, NULL),
                 QW_PIXEL_OK);
    CHECK(test_active_equals(&dst, start_dst));
    CHECK(test_padding_is_zero(&dst));
    CHECK_STATUS(qwpixel_composite(&dst, &src, INT32_MAX, INT32_MAX, NULL),
                 QW_PIXEL_OK);
    CHECK(test_active_equals(&dst, start_dst));
    CHECK(test_padding_is_zero(&dst));

    /* Padding-only row outside the source is still zeroed. */
    memset(dst.pixels, 0x5A, dst.size);
    for (i = 0; i < 3; ++i) {
        memcpy(dst.pixels + i * 15, start_dst + i * 9, 9);
    }
    {
        QwPixelImage one;
        memset(&one, 0, sizeof(one));
        one = test_make_image(1, 1, QW_PIXEL_RGB24, 0,
                              (const uint8_t[]){7, 8, 9}, 0);
        CHECK_STATUS(qwpixel_composite(&dst, &one, 0, 0, NULL), QW_PIXEL_OK);
        {
            const uint8_t expect_one[27] = {
                7,  8,  9,  10, 20, 30, 10, 20, 30,
                10, 20, 30, 10, 20, 30, 10, 20, 30,
                10, 20, 30, 10, 20, 30, 10, 20, 30,
            };
            CHECK(test_active_equals(&dst, expect_one));
            CHECK(test_padding_is_zero(&dst));
        }
        qwpixel_image_release(&one);
    }
    qwpixel_image_release(&src);
    qwpixel_image_release(&dst);
}

static int cancel_after(void *context) {
    int *state = (int *)context;
    ++state[0];
    return state[0] >= state[1];
}

static void test_cancel(void) {
    const uint8_t src_bytes[16] = {
        255, 0, 0, 128, 0, 255, 0, 128,
        0, 0, 255, 128, 255, 255, 255, 128,
    };
    QwPixelImage src;
    QwPixelImage dst;
    QwPixelCompositeOptions options;
    int state[2];
    uint8_t *guard;
    uint32_t x;

    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    src = test_make_image(2, 2, QW_PIXEL_RGBA32, 0, src_bytes, 0);
    CHECK_STATUS(qwpixel_image_alloc(&dst, 4, 4, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    guard = (uint8_t *)malloc(dst.size);
    CHECK(guard != NULL);
    memset(dst.pixels, 0xCC, dst.size);
    memcpy(guard, dst.pixels, dst.size);

    /* Immediate cancellation leaves the destination untouched. */
    qwpixel_composite_options_init(&options);
    state[0] = 0;
    state[1] = 1;
    options.cancel = cancel_after;
    options.cancel_context = state;
    CHECK_STATUS(qwpixel_composite(&dst, &src, 0, 0, &options),
                 QW_PIXEL_ERR_CANCELLED);
    CHECK_BYTES(dst.pixels, guard, dst.size, "composite cancel before row 0");
    CHECK_EQ(state[0], 1);

    /* Cancellation before row 1: row 0 written, rows 1.. untouched. */
    state[0] = 0;
    state[1] = 2;
    CHECK_STATUS(qwpixel_composite(&dst, &src, 0, 0, &options),
                 QW_PIXEL_ERR_CANCELLED);
    CHECK_EQ(state[0], 2);
    for (x = 0; x < 2; ++x) {
        const uint8_t *p = test_cpixel(&dst, x, 0);
        CHECK(!(p[0] == 0xCC && p[1] == 0xCC && p[2] == 0xCC && p[3] == 0xCC));
    }
    for (x = 2; x < 4; ++x) {
        const uint8_t *p = test_cpixel(&dst, x, 0);
        CHECK_EQ(p[0], 0xCC);
        CHECK_EQ(p[3], 0xCC);
    }
    for (x = 0; x < 4; ++x) {
        const uint8_t *p = test_cpixel(&dst, x, 1);
        CHECK_EQ(p[0], 0xCC);
        CHECK_EQ(p[3], 0xCC);
    }
    free(guard);
    qwpixel_image_release(&src);
    qwpixel_image_release(&dst);
}

int main(void) {
    test_hand_vectors();
    test_opacity_defaults_and_errors();
    test_clipping_and_padding();
    test_cancel();
    return test_finish("quirewise_pixel_composite_test");
}
