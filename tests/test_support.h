#ifndef QUIREWISE_PIXEL_TEST_SUPPORT_H
#define QUIREWISE_PIXEL_TEST_SUPPORT_H

/* Shared helpers for the quirewise-pixel tests.  Tests use only the public
 * header; this file is not installed. */

#include "quirewise/pixel/pixel.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_test_checks = 0;
static int g_test_failures = 0;

static void test_report_bytes(const char *file, int line, const char *label,
                              const void *actual_v, const void *expected_v,
                              size_t count) {
    const uint8_t *actual = (const uint8_t *)actual_v;
    const uint8_t *expected = (const uint8_t *)expected_v;
    size_t i;
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, label);
    for (i = 0; i < count; ++i) {
        if (actual[i] != expected[i]) {
            fprintf(stderr,
                    "  first mismatch at byte %zu: actual=%u expected=%u\n"
                    "  actual : ",
                    i, (unsigned)actual[i], (unsigned)expected[i]);
            for (size_t j = 0; j < count && j < 32u; ++j) {
                fprintf(stderr, "%02x ", (unsigned)actual[j]);
            }
            fprintf(stderr, "\n  expected: ");
            for (size_t j = 0; j < count && j < 32u; ++j) {
                fprintf(stderr, "%02x ", (unsigned)expected[j]);
            }
            fprintf(stderr, "\n");
            break;
        }
    }
}

#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_test_checks;                                                       \
        if (!(cond)) {                                                         \
            ++g_test_failures;                                                 \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                      \
    } while (0)

#define CHECK_EQ(actual, expected)                                             \
    do {                                                                       \
        long long a_ = (long long)(actual);                                    \
        long long e_ = (long long)(expected);                                  \
        ++g_test_checks;                                                       \
        if (a_ != e_) {                                                        \
            ++g_test_failures;                                                 \
            fprintf(stderr, "FAIL %s:%d: %s = %lld, expected %lld\n",          \
                    __FILE__, __LINE__, #actual, a_, e_);                      \
        }                                                                      \
    } while (0)

#define CHECK_STATUS(actual, expected)                                         \
    do {                                                                       \
        QwPixelStatus a_ = (actual);                                           \
        QwPixelStatus e_ = (expected);                                         \
        ++g_test_checks;                                                       \
        if (a_ != e_) {                                                        \
            ++g_test_failures;                                                 \
            fprintf(stderr, "FAIL %s:%d: %s = %d (%s), expected %d (%s)\n",    \
                    __FILE__, __LINE__, #actual, (int)a_,                      \
                    qwpixel_status_name(a_), (int)e_, qwpixel_status_name(e_));\
        }                                                                      \
    } while (0)

#define CHECK_BYTES(actual, expected, count, label)                            \
    do {                                                                       \
        ++g_test_checks;                                                       \
        if (memcmp((actual), (expected), (count)) != 0) {                      \
            ++g_test_failures;                                                 \
            test_report_bytes(__FILE__, __LINE__, (label), (actual),           \
                              (expected), (count));                            \
        }                                                                      \
    } while (0)

static inline int test_finish(const char *name) {
    if (g_test_failures == 0) {
        printf("%s: ok (%d checks)\n", name, g_test_checks);
        return 0;
    }
    fprintf(stderr, "%s: FAILED (%d of %d checks)\n", name, g_test_failures,
            g_test_checks);
    return 1;
}

static inline size_t test_channels(QwPixelFormat format) {
    return (size_t)qwpixel_format_channels(format);
}

/* Allocate an image with the requested stride and sentinel-filled padding.
 * tight (when non-NULL) is a row-major tight pixel array copied into the
 * active area; fill is the sentinel byte left in the padding. */
static inline QwPixelImage test_make_image(uint32_t width, uint32_t height,
                                           QwPixelFormat format, size_t stride,
                                           const uint8_t *tight,
                                           uint8_t fill) {
    QwPixelImage image;
    size_t channels = test_channels(format);
    size_t active = (size_t)width * channels;
    size_t y;
    memset(&image, 0, sizeof(image));
    if (qwpixel_image_alloc(&image, width, height, format, stride) !=
        QW_PIXEL_OK) {
        fprintf(stderr, "test_make_image: allocation failed\n");
        exit(2);
    }
    memset(image.pixels, fill, image.size);
    if (tight != NULL) {
        for (y = 0; y < (size_t)height; ++y) {
            memcpy(image.pixels + y * image.stride, tight + y * active,
                   active);
        }
    }
    return image;
}

static inline uint8_t *test_pixel(QwPixelImage *image, uint32_t x,
                                  uint32_t y) {
    return image->pixels + (size_t)y * image->stride +
           (size_t)x * test_channels(image->format);
}

static inline const uint8_t *test_cpixel(const QwPixelImage *image,
                                         uint32_t x, uint32_t y) {
    return image->pixels + (size_t)y * image->stride +
           (size_t)x * test_channels(image->format);
}

static inline int test_padding_is_zero(const QwPixelImage *image) {
    size_t channels = test_channels(image->format);
    size_t active = (size_t)image->width * channels;
    size_t y;
    size_t i;
    for (y = 0; y < (size_t)image->height; ++y) {
        const uint8_t *row = image->pixels + y * image->stride;
        for (i = active; i < image->stride; ++i) {
            if (row[i] != 0u) {
                return 0;
            }
        }
    }
    return 1;
}

static inline int test_active_equals(const QwPixelImage *image,
                                     const uint8_t *tight) {
    size_t active = (size_t)image->width * test_channels(image->format);
    size_t y;
    for (y = 0; y < (size_t)image->height; ++y) {
        if (memcmp(image->pixels + y * image->stride, tight + y * active,
                   active) != 0) {
            return 0;
        }
    }
    return 1;
}

/* Compare the active pixels of two images with the same format/size. */
static inline int test_active_same(const QwPixelImage *a,
                                   const QwPixelImage *b) {
    size_t channels;
    size_t active;
    size_t y;
    if (a->width != b->width || a->height != b->height ||
        a->format != b->format) {
        return 0;
    }
    channels = test_channels(a->format);
    active = (size_t)a->width * channels;
    for (y = 0; y < (size_t)a->height; ++y) {
        if (memcmp(a->pixels + y * a->stride, b->pixels + y * b->stride,
                   active) != 0) {
            return 0;
        }
    }
    return 1;
}

static inline void test_check_image(const QwPixelImage *image,
                                    const uint8_t *tight, const char *file,
                                    int line, const char *label) {
    size_t channels = test_channels(image->format);
    size_t active = (size_t)image->width * channels;
    size_t y;
    ++g_test_checks;
    for (y = 0; y < (size_t)image->height; ++y) {
        const uint8_t *row = image->pixels + y * image->stride;
        if (memcmp(row, tight + y * active, active) != 0) {
            ++g_test_failures;
            test_report_bytes(file, line, label, row, tight + y * active,
                              active);
            break;
        }
    }
    ++g_test_checks;
    if (!test_padding_is_zero(image)) {
        ++g_test_failures;
        fprintf(stderr, "FAIL %s:%d: %s (padding bytes are not zero)\n", file,
                line, label);
    }
}

/* Compare an image's active bytes with expected and check zero padding. */
#define CHECK_IMAGE(image, tight, label)                                       \
    test_check_image(&(image), (tight), __FILE__, __LINE__, (label))

#endif /* QUIREWISE_PIXEL_TEST_SUPPORT_H */
