/* Native sample view and RGBA8 preview tests.
 *
 * Reference fixtures: 21 synthetic pixel layouts under tests/data/native
 * (raw samples and expected RGBA8 preview files; expected files follow the
 * documented preview policies, with three expected files recomputed from the
 * raw bytes per policy - see tests/data/native/README.md and manifest.json).
 * Boundaries cover layout validation/overflow, loss authorization, float
 * NaN/Inf/HDR, premultiplied alpha, 10/12-bit bit alignment, planar/stride
 * padding, cancellation, budgets, and the unchanged legacy 8-bit ABI. */

#include "quirewise/pixel/native.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef QUIREWISE_PIXEL_NATIVE_TEST_DATA_DIR
#define QUIREWISE_PIXEL_NATIVE_TEST_DATA_DIR "."
#endif

static int failures = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);    \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

typedef enum SampleModel {
    MODEL_GRAY,
    MODEL_GRAY_ALPHA,
    MODEL_RGB,
    MODEL_RGBA,
    MODEL_RGBAX,
    MODEL_CMYK,
    MODEL_YCBCR
} SampleModel;

typedef struct SampleSpec {
    const char *name;
    uint32_t width;
    uint32_t height;
    SampleModel model;
    QwPixelSampleKind kind;
    uint32_t container_bits;
    uint32_t valid_bits;
    QwPixelBitAlignment bit_alignment;
    QwPixelEndianness endian;
    uint32_t planes;
    uint64_t stride;
    uint64_t plane_stride;
    uint32_t alignment_bytes;
    QwPixelAlphaAssociation alpha;
    QwPixelNativeCmykPolicy cmyk;
    QwPixelNativeYcbcrPolicy ycbcr;
    uint32_t expected_loss;
} SampleSpec;

#define LOSS_PREC QW_PIXEL_NATIVE_LOSS_PRECISION
#define LOSS_UNPREMUL QW_PIXEL_NATIVE_LOSS_ALPHA_UNPREMULTIPLIED
#define LOSS_EXTRA QW_PIXEL_NATIVE_LOSS_EXTRA_CHANNEL_DROPPED
#define LOSS_XFORM QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFORM
#define LOSS_TRANSFER QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFER
#define LOSS_PROFILE QW_PIXEL_NATIVE_LOSS_PROFILE_IGNORED
#define LOSS_CLAMP QW_PIXEL_NATIVE_LOSS_FLOAT_CLAMPED

static const SampleSpec samples[] = {
    {"gray8_padded", 4u, 3u, MODEL_GRAY, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 6u, 0u, 1u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, 0u},
    {"gray_alpha8", 4u, 3u, MODEL_GRAY_ALPHA, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 8u, 0u, 1u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, 0u},
    {"rgb8_padded", 4u, 3u, MODEL_RGB, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 14u, 0u, 1u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, 0u},
    {"rgba8_straight", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 16u, 0u, 1u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, 0u},
    {"rgba8_premul", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 16u, 0u, 1u,
     QW_PIXEL_ALPHA_PREMULTIPLIED, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_UNPREMUL},
    {"gray10_in_u16_le", 4u, 3u, MODEL_GRAY, QW_PIXEL_SAMPLE_UINT, 16u, 10u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 8u, 0u, 2u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"gray10_in_u16_be", 4u, 3u, MODEL_GRAY, QW_PIXEL_SAMPLE_UINT, 16u, 10u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_BIG, 1u, 8u, 0u, 2u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"rgb12_in_u16_le_padded", 4u, 3u, MODEL_RGB, QW_PIXEL_SAMPLE_UINT, 16u, 12u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 26u, 0u, 2u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"rgba12_in_u16_be", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_UINT, 16u, 12u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_BIG, 1u, 32u, 0u, 2u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"rgba16_le", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_UINT, 16u, 16u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 32u, 0u, 2u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"rgba16_be_planar", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_UINT, 16u, 16u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_BIG, 4u, 34u, 102u, 2u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"gray32_le", 4u, 3u, MODEL_GRAY, QW_PIXEL_SAMPLE_UINT, 32u, 32u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 16u, 0u, 4u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"rgb32_be", 4u, 3u, MODEL_RGB, QW_PIXEL_SAMPLE_UINT, 32u, 32u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_BIG, 1u, 48u, 0u, 4u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_PREC},
    {"gray_f16_le", 4u, 3u, MODEL_GRAY, QW_PIXEL_SAMPLE_FLOAT16, 16u, 16u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 8u, 0u, 2u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED,
     (uint32_t)(LOSS_PREC | LOSS_TRANSFER)},
    {"rgb_f16_le", 4u, 3u, MODEL_RGB, QW_PIXEL_SAMPLE_FLOAT16, 16u, 16u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 24u, 0u, 2u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED,
     (uint32_t)(LOSS_PREC | LOSS_TRANSFER)},
    {"rgba_f16_le", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_FLOAT16, 16u, 16u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 32u, 0u, 2u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED,
     (uint32_t)(LOSS_PREC | LOSS_TRANSFER)},
    {"gray_f32_le", 4u, 3u, MODEL_GRAY, QW_PIXEL_SAMPLE_FLOAT32, 32u, 32u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 16u, 0u, 4u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED,
     (uint32_t)(LOSS_PREC | LOSS_TRANSFER)},
    {"rgba_f32_be", 4u, 3u, MODEL_RGBA, QW_PIXEL_SAMPLE_FLOAT32, 32u, 32u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_BIG, 1u, 64u, 0u, 4u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED,
     (uint32_t)(LOSS_PREC | LOSS_TRANSFER)},
    {"cmyk8", 4u, 3u, MODEL_CMYK, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 16u, 0u, 1u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED, (uint32_t)LOSS_XFORM},
    {"ycbcr8", 4u, 3u, MODEL_YCBCR, QW_PIXEL_SAMPLE_UINT, 8u, 8u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_NONE, 1u, 12u, 0u, 1u,
     QW_PIXEL_ALPHA_NONE, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL, (uint32_t)LOSS_XFORM},
    {"rgbax5_u16_le", 4u, 3u, MODEL_RGBAX, QW_PIXEL_SAMPLE_UINT, 16u, 16u,
     QW_PIXEL_BIT_ALIGNMENT_DEFAULT, QW_PIXEL_ENDIAN_LITTLE, 1u, 40u, 0u, 2u,
     QW_PIXEL_ALPHA_STRAIGHT, QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED,
     QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED,
     (uint32_t)(LOSS_PREC | LOSS_EXTRA)},
};

static uint32_t model_channels(SampleModel model) {
    switch (model) {
    case MODEL_GRAY: return 1u;
    case MODEL_GRAY_ALPHA: return 2u;
    case MODEL_RGB: return 3u;
    case MODEL_RGBA: return 4u;
    case MODEL_RGBAX: return 5u;
    case MODEL_CMYK: return 4u;
    case MODEL_YCBCR: return 3u;
    }
    return 0u;
}

static QwPixelColorSpace model_color_space(SampleModel model) {
    switch (model) {
    case MODEL_GRAY:
    case MODEL_GRAY_ALPHA: return QW_PIXEL_COLOR_SPACE_GRAY;
    case MODEL_RGB:
    case MODEL_RGBA:
    case MODEL_RGBAX: return QW_PIXEL_COLOR_SPACE_RGB;
    case MODEL_CMYK: return QW_PIXEL_COLOR_SPACE_CMYK;
    case MODEL_YCBCR: return QW_PIXEL_COLOR_SPACE_YCBCR;
    }
    return QW_PIXEL_COLOR_SPACE_GRAY;
}

static void fill_roles(QwPixelNativeBuffer *b, SampleModel model) {
    switch (model) {
    case MODEL_GRAY:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
        break;
    case MODEL_GRAY_ALPHA:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
        b->channel_roles[1] = QW_PIXEL_CHANNEL_ALPHA;
        break;
    case MODEL_RGB:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        b->channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        b->channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        break;
    case MODEL_RGBA:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        b->channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        b->channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        b->channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        break;
    case MODEL_RGBAX:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        b->channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        b->channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        b->channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        b->channel_roles[4] = QW_PIXEL_CHANNEL_EXTRA;
        break;
    case MODEL_CMYK:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_CYAN;
        b->channel_roles[1] = QW_PIXEL_CHANNEL_MAGENTA;
        b->channel_roles[2] = QW_PIXEL_CHANNEL_YELLOW;
        b->channel_roles[3] = QW_PIXEL_CHANNEL_KEY;
        break;
    case MODEL_YCBCR:
        b->channel_roles[0] = QW_PIXEL_CHANNEL_LUMA;
        b->channel_roles[1] = QW_PIXEL_CHANNEL_CB;
        b->channel_roles[2] = QW_PIXEL_CHANNEL_CR;
        break;
    }
}

static void build_sample(const SampleSpec *s, const uint8_t *data, size_t size,
                         QwPixelNativeBuffer *b) {
    uint32_t channels = model_channels(s->model);
    uint32_t p;
    qwpixel_native_buffer_init(b);
    b->data = data;
    b->byte_size = size;
    b->width = s->width;
    b->height = s->height;
    b->channel_count = channels;
    fill_roles(b, s->model);
    b->sample_kind = s->kind;
    b->container_bits = s->container_bits;
    b->valid_bits = s->valid_bits;
    b->bit_alignment = s->bit_alignment;
    b->endian = s->endian;
    b->plane_count = s->planes;
    for (p = 0u; p < s->planes; ++p) {
        b->planes[p].offset = s->planes == 1u ? 0u : (uint64_t)p * s->plane_stride;
        b->planes[p].stride = s->stride;
        b->planes[p].height = s->height;
        b->planes[p].channels = s->planes == 1u ? channels : 1u;
    }
    b->alignment_bytes = s->alignment_bytes;
    b->color_space = model_color_space(s->model);
    b->alpha_association = s->alpha;
    b->ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
    b->flags = 0u;
    b->icc_profile = NULL;
    b->icc_profile_size = 0u;
    b->owner_token = NULL;
}

static uint8_t *load_file(const char *folder, const char *name, const char *suffix,
                          size_t *out_size) {
    char path[1200];
    FILE *f;
    long len;
    uint8_t *buffer;
    int written = snprintf(path, sizeof(path), "%s/%s/%s%s",
                           QUIREWISE_PIXEL_NATIVE_TEST_DATA_DIR, folder, name,
                           suffix);
    if (written < 0 || (size_t)written >= sizeof(path)) return NULL;
    f = fopen(path, "rb");
    if (f == NULL) return NULL;
    if (fseek(f, 0L, SEEK_END) != 0) { fclose(f); return NULL; }
    len = ftell(f);
    if (len <= 0L || fseek(f, 0L, SEEK_SET) != 0) { fclose(f); return NULL; }
    buffer = (uint8_t *)malloc((size_t)len);
    if (buffer == NULL || fread(buffer, 1u, (size_t)len, f) != (size_t)len) {
        free(buffer);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_size = (size_t)len;
    return buffer;
}

static const SampleSpec *find_sample(const char *name) {
    size_t i;
    for (i = 0u; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        if (strcmp(samples[i].name, name) == 0) return &samples[i];
    }
    return NULL;
}

static void expect_validate(const QwPixelNativeBuffer *b,
                            QwPixelStatus want_status,
                            QwPixelNativeDiagnosticReason want_reason,
                            const char *label) {
    QwPixelNativeDiagnostic diag;
    QwPixelStatus status;
    qwpixel_native_diagnostic_init(&diag);
    status = qwpixel_native_validate(b, &diag);
    if (status != want_status || diag.reason != want_reason) {
        fprintf(stderr, "FAIL validate %s: status=%d reason=%s "
                        "(want %d/%s)%s%s\n", label, (int)status,
                qwpixel_native_diagnostic_reason_name(diag.reason),
                (int)want_status,
                qwpixel_native_diagnostic_reason_name(want_reason),
                diag.detail != NULL ? " detail=" : "",
                diag.detail != NULL ? diag.detail : "");
        ++failures;
    }
}

static void test_reference_samples(void) {
    size_t i;
    for (i = 0u; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        const SampleSpec *s = &samples[i];
        uint8_t *raw;
        uint8_t *expected;
        uint8_t *snapshot;
        size_t raw_size = 0u, expected_size = 0u;
        QwPixelNativeBuffer b;
        QwPixelNativePreviewOptions options;
        QwPixelNativePreviewReport report;
        QwPixelNativeDiagnostic diag;
        QwPixelImage out;
        QwPixelStatus status;
        uint32_t expected_extras = 0u;
        uint32_t want_policy;

        raw = load_file("samples", s->name, ".raw", &raw_size);
        expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
        if (raw == NULL || expected == NULL || raw_size == 0u ||
            expected_size != (size_t)s->width * s->height * 4u) {
            fprintf(stderr, "FAIL sample fixture %s missing/short\n", s->name);
            ++failures;
            free(raw); free(expected);
            continue;
        }
        build_sample(s, raw, raw_size, &b);
        qwpixel_native_diagnostic_init(&diag);
        status = qwpixel_native_validate(&b, &diag);
        if (status != QW_PIXEL_OK || diag.reason != QW_PIXEL_NATIVE_DIAG_NONE) {
            fprintf(stderr, "FAIL sample %s validate: status=%d reason=%s\n",
                    s->name, (int)status,
                    qwpixel_native_diagnostic_reason_name(diag.reason));
            ++failures;
        }
        qwpixel_native_preview_options_init(&options);
        options.cmyk_policy = s->cmyk;
        options.ycbcr_policy = s->ycbcr;
        options.loss_allowance = s->expected_loss;
        qwpixel_native_preview_report_init(&report);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        snapshot = (uint8_t *)malloc(raw_size);
        if (snapshot == NULL) {
            free(raw); free(expected);
            ++failures;
            continue;
        }
        memcpy(snapshot, raw, raw_size);
        status = qwpixel_native_preview(&b, &out, &options, &report, &diag);
        if (status != QW_PIXEL_OK) {
            fprintf(stderr, "FAIL sample %s preview: status=%d reason=%s detail=%s\n",
                    s->name, (int)status,
                    qwpixel_native_diagnostic_reason_name(diag.reason),
                    diag.detail != NULL ? diag.detail : "");
            ++failures;
        } else {
            if (out.format != QW_PIXEL_RGBA32 || out.width != s->width ||
                out.height != s->height || out.stride != (size_t)s->width * 4u ||
                out.size != expected_size || out.pixels == NULL ||
                memcmp(out.pixels, expected, expected_size) != 0) {
                fprintf(stderr, "FAIL sample %s preview bytes/layout\n", s->name);
                ++failures;
            }
            if (s->model == MODEL_RGBAX) expected_extras = 1u;
            if (report.loss_flags != s->expected_loss ||
                report.extra_channels_dropped != expected_extras ||
                report.source_pixels != (uint64_t)s->width * s->height ||
                report.source_valid_bits != s->valid_bits ||
                report.clamped_samples != 0u) {
                fprintf(stderr, "FAIL sample %s report loss=%u extras=%u "
                                "pixels=%llu valid=%u clamped=%llu\n",
                        s->name, report.loss_flags,
                        report.extra_channels_dropped,
                        (unsigned long long)report.source_pixels,
                        report.source_valid_bits,
                        (unsigned long long)report.clamped_samples);
                ++failures;
            }
            want_policy = s->model == MODEL_CMYK ? (uint32_t)s->cmyk : 0u;
            if (report.cmyk_policy != want_policy) {
                fprintf(stderr, "FAIL sample %s cmyk policy report\n", s->name);
                ++failures;
            }
            want_policy = s->model == MODEL_YCBCR ? (uint32_t)s->ycbcr : 0u;
            if (report.ycbcr_policy != want_policy) {
                fprintf(stderr, "FAIL sample %s ycbcr policy report\n", s->name);
                ++failures;
            }
            qwpixel_image_release(&out);
        }
        if (memcmp(snapshot, raw, raw_size) != 0) {
            fprintf(stderr, "FAIL sample %s native bytes modified\n", s->name);
            ++failures;
        }
        free(snapshot);
        free(raw);
        free(expected);
    }
    printf("native reference samples: %u cases\n",
           (unsigned)(sizeof(samples) / sizeof(samples[0])));
}

static const uint16_t gray_storage[8] = {
    0x0102u, 0x0304u, 0x0506u, 0x0708u, 0x090au, 0x0b0cu, 0x0d0eu, 0x0f10u
};

static void make_gray8_base(QwPixelNativeBuffer *b) {
    qwpixel_native_buffer_init(b);
    b->data = (const uint8_t *)gray_storage;
    b->byte_size = sizeof(gray_storage);
    b->width = 4u;
    b->height = 3u;
    b->channel_count = 1u;
    b->channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
    b->sample_kind = QW_PIXEL_SAMPLE_UINT;
    b->container_bits = 8u;
    b->valid_bits = 8u;
    b->bit_alignment = QW_PIXEL_BIT_ALIGNMENT_DEFAULT;
    b->endian = QW_PIXEL_ENDIAN_NONE;
    b->plane_count = 1u;
    b->planes[0].offset = 0u;
    b->planes[0].stride = 4u;
    b->planes[0].height = 3u;
    b->planes[0].channels = 1u;
    b->alignment_bytes = 1u;
    b->color_space = QW_PIXEL_COLOR_SPACE_GRAY;
    b->alpha_association = QW_PIXEL_ALPHA_NONE;
    b->ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
}

static void test_validation_boundaries(void) {
    QwPixelNativeBuffer base;
    QwPixelNativeBuffer b;
    QwPixelNativeDiagnostic diag;
    make_gray8_base(&base);
    qwpixel_native_diagnostic_init(&diag);
    CHECK(qwpixel_native_validate(&base, &diag) == QW_PIXEL_OK &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_NONE,
          "valid gray8 base validates");
    CHECK(qwpixel_native_validate(&base, NULL) == QW_PIXEL_OK,
          "validate accepts NULL diagnostic");

    qwpixel_native_diagnostic_init(&diag);
    CHECK(qwpixel_native_validate(NULL, &diag) ==
              QW_PIXEL_ERR_INVALID_ARGUMENT &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_NULL_ARGUMENT,
          "NULL buffer diagnostic");

    b = base; b.struct_size = 1u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_STRUCT_SIZE, "struct_size");
    b = base; b.flags = 1u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_FLAGS, "flags");
    b = base; b.ownership = (QwPixelNativeOwnership)0;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_OWNERSHIP, "ownership");
    b = base; b.data = NULL;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_DATA, "data NULL");
    b = base; b.byte_size = 0u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_BYTE_SIZE, "byte_size zero");
    b = base; b.width = 0u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_DIMENSION, "width zero");
    b = base; b.height = 0u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_DIMENSION, "height zero");
    /* B boundary: u32 width 4294967295 x height 4 (and the other huge shape)
     * must be rejected before any allocation via 64-bit-safe checks. */
    b = base; b.width = 4294967295u; b.height = 4u;
    expect_validate(&b, QW_PIXEL_ERR_RESOURCE_LIMIT,
                    QW_PIXEL_NATIVE_DIAG_DIMENSION, "B u32 gray huge width");
    b = base; b.width = 100000u; b.height = 100000u;
    expect_validate(&b, QW_PIXEL_ERR_RESOURCE_LIMIT,
                    QW_PIXEL_NATIVE_DIAG_DIMENSION, "B u16 rgba huge dims");
    b = base; b.width = 32769u; b.height = 3u;
    expect_validate(&b, QW_PIXEL_ERR_RESOURCE_LIMIT,
                    QW_PIXEL_NATIVE_DIAG_DIMENSION, "width over 32768");
    b = base; b.channel_count = 0u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_CHANNEL_COUNT, "channel_count zero");
    b = base; b.channel_count = 9u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_CHANNEL_COUNT, "channel_count 9");
    b = base; b.sample_kind = (QwPixelSampleKind)99;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_SAMPLE_KIND, "sample_kind invalid");
    b = base; b.container_bits = 24u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_CONTAINER_BITS, "container 24");
    b = base; b.valid_bits = 9u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_VALID_BITS, "valid_bits 9 in 8");
    b = base; b.container_bits = 16u; b.valid_bits = 11u;
    b.endian = QW_PIXEL_ENDIAN_LITTLE;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_VALID_BITS, "valid_bits 11 in 16");
    b = base; b.bit_alignment = (QwPixelBitAlignment)9;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_BIT_ALIGNMENT, "bit alignment 9");
    b = base; b.endian = QW_PIXEL_ENDIAN_LITTLE;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ENDIAN, "single byte must be NONE");
    b = base; b.container_bits = 16u; b.valid_bits = 16u;
    b.endian = QW_PIXEL_ENDIAN_NONE;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ENDIAN, "16-bit needs endian");
    b = base; b.channel_roles[0] = (QwPixelChannelRole)99;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE, "invalid role");
    b = base; b.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE, "gray role mismatch");
    b = base; b.color_space = (QwPixelColorSpace)0;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_COLOR_SPACE, "color space invalid");
    b = base; b.color_space = QW_PIXEL_COLOR_SPACE_RGB;
    b.channel_count = 3u; b.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
    b.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
    b.channel_roles[2] = QW_PIXEL_CHANNEL_EXTRA;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE, "rgb role mismatch");
    b = base; b.color_space = QW_PIXEL_COLOR_SPACE_RGB;
    b.channel_count = 4u; b.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
    b.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
    b.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
    b.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
    b.alpha_association = QW_PIXEL_ALPHA_NONE;
    b.planes[0].channels = 4u; b.planes[0].stride = 16u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                    "RGBA without alpha association");
    b = base; b.color_space = QW_PIXEL_COLOR_SPACE_CMYK;
    b.channel_count = 4u; b.channel_roles[0] = QW_PIXEL_CHANNEL_CYAN;
    b.channel_roles[1] = QW_PIXEL_CHANNEL_MAGENTA;
    b.channel_roles[2] = QW_PIXEL_CHANNEL_YELLOW;
    b.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
    b.planes[0].channels = 4u; b.planes[0].stride = 16u;
    expect_validate(&b, QW_PIXEL_ERR_UNSUPPORTED,
                    QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT, "CMYK wrong role");
    b = base; b.color_space = QW_PIXEL_COLOR_SPACE_CMYK;
    b.channel_count = 4u; b.channel_roles[0] = QW_PIXEL_CHANNEL_CYAN;
    b.channel_roles[1] = QW_PIXEL_CHANNEL_MAGENTA;
    b.channel_roles[2] = QW_PIXEL_CHANNEL_YELLOW;
    b.channel_roles[3] = QW_PIXEL_CHANNEL_KEY;
    b.alpha_association = QW_PIXEL_ALPHA_STRAIGHT;
    b.planes[0].channels = 4u; b.planes[0].stride = 16u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                    "CMYK alpha association");
    b = base; b.color_space = QW_PIXEL_COLOR_SPACE_YCBCR;
    b.channel_count = 3u; b.channel_roles[0] = QW_PIXEL_CHANNEL_LUMA;
    b.channel_roles[1] = QW_PIXEL_CHANNEL_CB;
    b.channel_roles[2] = QW_PIXEL_CHANNEL_CR;
    b.planes[0].channels = 3u; b.planes[0].stride = 12u;
    b.icc_profile = (const uint8_t *)"x"; b.icc_profile_size = 0u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ICC_PROFILE, "ICC pointer without size");
    b = base; b.icc_profile = NULL; b.icc_profile_size = 3u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ICC_PROFILE, "ICC size without pointer");
    b = base; b.plane_count = 0u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_PLANE_COUNT, "plane_count zero");
    b = base; b.plane_count = 2u;
    expect_validate(&b, QW_PIXEL_ERR_UNSUPPORTED,
                    QW_PIXEL_NATIVE_DIAG_PLANE_COUNT,
                    "plane_count not 1/channel_count");
    b = base; b.planes[0].height = 2u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_PLANE_LAYOUT, "plane height");
    b = base; b.planes[0].channels = 2u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_PLANE_LAYOUT, "plane channels");
    b = base; b.planes[0].stride = 3u; b.byte_size = 12u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_STRIDE, "stride < row bytes");
    b = base; b.byte_size = 11u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_BYTE_SIZE, "byte_size too small");
    b = base; b.planes[0].stride = 5u; b.byte_size = 20u;
    b.alignment_bytes = 2u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ALIGNMENT, "stride misaligned");
    b = base; b.data = (const uint8_t *)gray_storage + 1u;
    b.byte_size = sizeof(gray_storage) - 1u;
    b.alignment_bytes = 2u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_ALIGNMENT, "data misaligned");
    /* Planar overlap. */
    b = base; b.width = 2u; b.height = 2u; b.channel_count = 4u;
    b.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
    b.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
    b.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
    b.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
    b.color_space = QW_PIXEL_COLOR_SPACE_RGB;
    b.alpha_association = QW_PIXEL_ALPHA_STRAIGHT;
    b.plane_count = 4u;
    {
        uint32_t p;
        for (p = 0u; p < 4u; ++p) {
            b.planes[p].offset = p == 0u ? 0u : p == 1u ? 1u : p == 2u ? 4u : 6u;
            b.planes[p].stride = 2u;
            b.planes[p].height = 2u;
            b.planes[p].channels = 1u;
        }
    }
    b.byte_size = 12u;
    expect_validate(&b, QW_PIXEL_ERR_INVALID_ARGUMENT,
                    QW_PIXEL_NATIVE_DIAG_OVERLAP, "plane overlap");
    /* 64-bit overflow in stride/extent and offset. */
    b = base; b.planes[0].stride = UINT64_MAX;
    expect_validate(&b, QW_PIXEL_ERR_RESOURCE_LIMIT,
                    QW_PIXEL_NATIVE_DIAG_OVERFLOW, "stride extent overflow");
    b = base; b.planes[0].offset = UINT64_MAX;
    expect_validate(&b, QW_PIXEL_ERR_RESOURCE_LIMIT,
                    QW_PIXEL_NATIVE_DIAG_OVERFLOW, "offset extent overflow");
    b = base; b.planes[0].stride = (uint64_t)UINT64_MAX - 1u;
    b.height = 3u;
    expect_validate(&b, QW_PIXEL_ERR_RESOURCE_LIMIT,
                    QW_PIXEL_NATIVE_DIAG_OVERFLOW, "height*stride overflow");
    printf("native validation boundaries: done\n");
}

static void expect_preview_fail(const QwPixelNativeBuffer *b,
                                const QwPixelNativePreviewOptions *options,
                                QwPixelStatus want_status,
                                QwPixelNativeDiagnosticReason want_reason,
                                const char *label) {
    QwPixelImage out;
    QwPixelNativePreviewReport report;
    QwPixelNativeDiagnostic diag;
    QwPixelStatus status;
    memset(&out, 0, sizeof(out));
    qwpixel_native_preview_report_init(&report);
    qwpixel_native_diagnostic_init(&diag);
    status = qwpixel_native_preview(b, &out, options, &report, &diag);
    if (status != want_status || diag.reason != want_reason ||
        out.pixels != NULL || out.size != 0u || out.width != 0u) {
        fprintf(stderr, "FAIL preview %s: status=%d reason=%s pixels=%p "
                        "want %d/%s\n", label, (int)status,
                qwpixel_native_diagnostic_reason_name(diag.reason),
                (void *)out.pixels, (int)want_status,
                qwpixel_native_diagnostic_reason_name(want_reason));
        ++failures;
    }
    qwpixel_image_release(&out);
}

typedef struct CancelCtx {
    int polls;
    int cancel_at;
} CancelCtx;

static int cancel_cb(void *user) {
    CancelCtx *ctx = (CancelCtx *)user;
    ctx->polls++;
    return ctx->cancel_at > 0 && ctx->polls >= ctx->cancel_at;
}

static void test_loss_policy_boundaries(void) {
    const SampleSpec *s;
    uint8_t *raw, *expected;
    size_t raw_size = 0u, expected_size = 0u;
    QwPixelNativeBuffer b;
    QwPixelNativePreviewOptions opt;
    QwPixelNativePreviewReport rep;
    QwPixelNativeDiagnostic diag;
    QwPixelImage out;
    QwPixelStatus status;

    /* gray10 requires PRECISION authorization and reports it on refusal. */
    s = find_sample("gray10_in_u16_le");
    raw = load_file("samples", s->name, ".raw", &raw_size);
    expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
    CHECK(raw != NULL && expected != NULL, "gray10 fixtures");
    if (raw != NULL) {
        build_sample(s, raw, raw_size, &b);
        qwpixel_native_preview_options_init(&opt);
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_UNSUPPORTED &&
                  diag.reason == QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED &&
                  out.pixels == NULL &&
                  rep.loss_flags == (uint32_t)LOSS_PREC,
              "loss not allowed refuses and reports");
        opt.loss_allowance = (uint32_t)LOSS_PREC;
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  memcmp(out.pixels, expected, expected_size) == 0,
              "explicitly allowed precision loss succeeds");
        qwpixel_image_release(&out);
        free(raw); free(expected);
    }

    /* rgbax5 requires both PRECISION and EXTRA_CHANNEL_DROPPED. */
    s = find_sample("rgbax5_u16_le");
    raw = load_file("samples", s->name, ".raw", &raw_size);
    expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
    CHECK(raw != NULL && expected != NULL, "rgbax5 fixtures");
    if (raw != NULL) {
        build_sample(s, raw, raw_size, &b);
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = (uint32_t)LOSS_PREC;
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_UNSUPPORTED &&
                  diag.reason == QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED &&
                  rep.loss_flags == (uint32_t)(LOSS_PREC | LOSS_EXTRA) &&
                  out.pixels == NULL,
              "extra channel drop needs explicit allowance");
        opt.loss_allowance = (uint32_t)(LOSS_PREC | LOSS_EXTRA);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  memcmp(out.pixels, expected, expected_size) == 0 &&
                  rep.extra_channels_dropped == 1u,
              "extras dropped only with allowance");
        qwpixel_image_release(&out);
        free(raw); free(expected);
    }

    /* ICC profile is never applied; it needs PROFILE_IGNORED authorization. */
    s = find_sample("rgba8_straight");
    raw = load_file("samples", s->name, ".raw", &raw_size);
    expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
    CHECK(raw != NULL && expected != NULL, "rgba8 fixtures");
    if (raw != NULL) {
        static const uint8_t profile[4] = {'b', 'a', 'd', '!'};
        build_sample(s, raw, raw_size, &b);
        b.icc_profile = profile;
        b.icc_profile_size = sizeof(profile);
        qwpixel_native_preview_options_init(&opt);
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_UNSUPPORTED &&
                  rep.loss_flags == (uint32_t)LOSS_PROFILE &&
                  out.pixels == NULL,
              "ICC profile ignored requires allowance");
        opt.loss_allowance = (uint32_t)LOSS_PROFILE;
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  memcmp(out.pixels, expected, expected_size) == 0,
              "ICC profile explicitly ignored gives raw RGB");
        qwpixel_image_release(&out);
        free(raw); free(expected);
    }

    /* CMYK and YCbCr require explicit policies. */
    s = find_sample("cmyk8");
    raw = load_file("samples", s->name, ".raw", &raw_size);
    expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
    CHECK(raw != NULL && expected != NULL, "cmyk fixtures");
    if (raw != NULL) {
        build_sample(s, raw, raw_size, &b);
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = (uint32_t)LOSS_XFORM;
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_UNSUPPORTED &&
                  diag.reason == QW_PIXEL_NATIVE_DIAG_POLICY &&
                  out.pixels == NULL,
              "CMYK without policy refused");
        opt.cmyk_policy = QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE;
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  memcmp(out.pixels, expected, expected_size) == 0,
              "CMYK explicit NAIVE policy succeeds");
        qwpixel_image_release(&out);
        free(raw); free(expected);
    }
    s = find_sample("ycbcr8");
    raw = load_file("samples", s->name, ".raw", &raw_size);
    expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
    CHECK(raw != NULL && expected != NULL, "ycbcr fixtures");
    if (raw != NULL) {
        build_sample(s, raw, raw_size, &b);
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = (uint32_t)LOSS_XFORM;
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_UNSUPPORTED &&
                  diag.reason == QW_PIXEL_NATIVE_DIAG_POLICY &&
                  out.pixels == NULL,
              "YCbCr without policy refused");
        opt.ycbcr_policy = QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL;
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  memcmp(out.pixels, expected, expected_size) == 0,
              "YCbCr explicit BT601_FULL policy succeeds");
        qwpixel_image_release(&out);
        free(raw); free(expected);
    }

    /* Policy applicability and unknown fields. */
    s = find_sample("rgb8_padded");
    raw = load_file("samples", s->name, ".raw", &raw_size);
    CHECK(raw != NULL, "rgb8 fixture");
    if (raw != NULL) {
        build_sample(s, raw, raw_size, &b);
        qwpixel_native_preview_options_init(&opt);
        opt.cmyk_policy = QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE;
        expect_preview_fail(&b, &opt, QW_PIXEL_ERR_INVALID_ARGUMENT,
                            QW_PIXEL_NATIVE_DIAG_POLICY,
                            "CMYK policy on RGB");
        qwpixel_native_preview_options_init(&opt);
        opt.ycbcr_policy = QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL;
        expect_preview_fail(&b, &opt, QW_PIXEL_ERR_INVALID_ARGUMENT,
                            QW_PIXEL_NATIVE_DIAG_POLICY,
                            "YCbCr policy on RGB");
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = 0x80000000u;
        expect_preview_fail(&b, &opt, QW_PIXEL_ERR_INVALID_ARGUMENT,
                            QW_PIXEL_NATIVE_DIAG_LOSS_ALLOWANCE,
                            "unknown loss allowance bit");
        qwpixel_native_preview_options_init(&opt);
        opt.struct_size = 1u;
        expect_preview_fail(&b, &opt, QW_PIXEL_ERR_INVALID_ARGUMENT,
                            QW_PIXEL_NATIVE_DIAG_STRUCT_SIZE,
                            "preview options struct_size");
        free(raw);
    }
    printf("native loss/policy boundaries: done\n");
}

static void make_float_gray_buffer(QwPixelNativeBuffer *b,
                                   const uint32_t *words, uint32_t count) {
    qwpixel_native_buffer_init(b);
    b->data = (const uint8_t *)words;
    b->byte_size = (size_t)count * 4u;
    b->width = count;
    b->height = 1u;
    b->channel_count = 1u;
    b->channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
    b->sample_kind = QW_PIXEL_SAMPLE_FLOAT32;
    b->container_bits = 32u;
    b->valid_bits = 32u;
    b->endian = QW_PIXEL_ENDIAN_LITTLE;
    b->plane_count = 1u;
    b->planes[0].offset = 0u;
    b->planes[0].stride = (uint64_t)count * 4u;
    b->planes[0].height = 1u;
    b->planes[0].channels = 1u;
    b->alignment_bytes = 4u;
    b->color_space = QW_PIXEL_COLOR_SPACE_GRAY;
    b->alpha_association = QW_PIXEL_ALPHA_NONE;
    b->ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
}

static void test_float_boundaries(void) {
    uint32_t words[4];
    uint32_t snapshot[4];
    QwPixelNativeBuffer b;
    QwPixelNativePreviewOptions opt;
    QwPixelNativePreviewReport rep;
    QwPixelNativeDiagnostic diag;
    QwPixelImage out;
    QwPixelStatus status;

    /* NaN / Inf reject before writing, for f32 and f16. */
    words[0] = 0x3E800000u; /* 0.25 */
    words[1] = 0x7FC00000u; /* NaN */
    words[2] = 0x3F000000u; /* 0.5 */
    words[3] = 0x3F800000u; /* 1.0 */
    make_float_gray_buffer(&b, words, 4u);
    memcpy(snapshot, words, sizeof(words));
    qwpixel_native_preview_options_init(&opt);
    opt.loss_allowance = QW_PIXEL_NATIVE_LOSS_ALL;
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_ERR_INVALID_ARGUMENT &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_NONFINITE &&
              diag.channel == 0u && out.pixels == NULL,
          "f32 NaN rejected before write");
    CHECK(memcmp(snapshot, words, sizeof(words)) == 0,
          "f32 NaN source bytes unchanged");

    words[0] = 0x3F000000u;
    words[1] = 0x7F800000u; /* +Inf */
    words[2] = 0xFF800000u; /* -Inf */
    words[3] = 0x3F800000u;
    make_float_gray_buffer(&b, words, 4u);
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_ERR_INVALID_ARGUMENT &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_NONFINITE &&
              out.pixels == NULL,
          "f32 +Inf/-Inf rejected");

    {
        uint16_t half[2] = {0x3C00u, 0x7C00u}; /* 1.0, +Inf */
        QwPixelNativeBuffer hb;
        qwpixel_native_buffer_init(&hb);
        hb.data = (const uint8_t *)half;
        hb.byte_size = sizeof(half);
        hb.width = 2u; hb.height = 1u; hb.channel_count = 1u;
        hb.channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
        hb.sample_kind = QW_PIXEL_SAMPLE_FLOAT16;
        hb.container_bits = 16u; hb.valid_bits = 16u;
        hb.endian = QW_PIXEL_ENDIAN_LITTLE;
        hb.plane_count = 1u;
        hb.planes[0].offset = 0u; hb.planes[0].stride = 4u;
        hb.planes[0].height = 1u; hb.planes[0].channels = 1u;
        hb.alignment_bytes = 2u;
        hb.color_space = QW_PIXEL_COLOR_SPACE_GRAY;
        hb.alpha_association = QW_PIXEL_ALPHA_NONE;
        hb.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&hb, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_INVALID_ARGUMENT &&
                  diag.reason == QW_PIXEL_NATIVE_DIAG_NONFINITE &&
                  out.pixels == NULL,
              "f16 Inf rejected");
    }

    /* Finite HDR / negative clamp with explicit loss; missing allowance refuses. */
    words[0] = 0x40000000u; /* 2.0 */
    words[1] = 0xBE800000u; /* -0.25 */
    words[2] = 0x00000000u; /* 0.0 */
    words[3] = 0x3F000000u; /* 0.5 */
    make_float_gray_buffer(&b, words, 4u);
    qwpixel_native_preview_options_init(&opt);
    opt.loss_allowance = (uint32_t)(LOSS_PREC | LOSS_TRANSFER);
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_ERR_UNSUPPORTED &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED &&
              rep.loss_flags ==
                  (uint32_t)(LOSS_PREC | LOSS_TRANSFER | LOSS_CLAMP) &&
              rep.clamped_samples == 2u && out.pixels == NULL,
          "HDR clamp needs explicit allowance and counts 2");
    opt.loss_allowance = QW_PIXEL_NATIVE_LOSS_ALL;
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
              out.width == 4u && out.height == 1u &&
              out.size == 16u && out.format == QW_PIXEL_RGBA32,
          "HDR clamp preview succeeds with allowance");
    if (status == QW_PIXEL_OK && out.pixels != NULL) {
        static const uint8_t expected[16] = {
            255u, 255u, 255u, 255u, /* 2.0 -> clamp 1 -> 255 */
            0u, 0u, 0u, 255u,       /* -0.25 -> clamp 0 -> 0 */
            0u, 0u, 0u, 255u,       /* 0.0 -> 0 */
            188u, 188u, 188u, 255u  /* 0.5 linear -> sRGB 188 */
        };
        CHECK(memcmp(out.pixels, expected, sizeof(expected)) == 0,
              "HDR clamp bytes");
    }
    qwpixel_image_release(&out);

    /* Premultiplied float with alpha 0 must not divide by zero. */
    {
        uint32_t rgba_words[4 * 4];
        QwPixelNativeBuffer pb;
        uint32_t k;
        for (k = 0u; k < 4u; ++k) {
            rgba_words[k * 4u + 0u] = 0x3F000000u; /* 0.5 */
            rgba_words[k * 4u + 1u] = 0x3F000000u;
            rgba_words[k * 4u + 2u] = 0x3F000000u;
            rgba_words[k * 4u + 3u] = 0x7FC00000u;
        }
        /* Non-finite alpha rejected like any other channel. */
        qwpixel_native_buffer_init(&pb);
        pb.data = (const uint8_t *)rgba_words;
        pb.byte_size = sizeof(rgba_words);
        pb.width = 4u; pb.height = 1u; pb.channel_count = 4u;
        pb.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        pb.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        pb.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        pb.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        pb.sample_kind = QW_PIXEL_SAMPLE_FLOAT32;
        pb.container_bits = 32u; pb.valid_bits = 32u;
        pb.endian = QW_PIXEL_ENDIAN_LITTLE;
        pb.plane_count = 1u;
        pb.planes[0].offset = 0u; pb.planes[0].stride = 64u;
        pb.planes[0].height = 1u; pb.planes[0].channels = 4u;
        pb.alignment_bytes = 4u;
        pb.color_space = QW_PIXEL_COLOR_SPACE_RGB;
        pb.alpha_association = QW_PIXEL_ALPHA_PREMULTIPLIED;
        pb.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = QW_PIXEL_NATIVE_LOSS_ALL;
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&pb, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_ERR_INVALID_ARGUMENT &&
                  diag.reason == QW_PIXEL_NATIVE_DIAG_NONFINITE &&
                  out.pixels == NULL,
              "f32 premul NaN alpha rejected");
        /* Now alpha 0 and finite premultiplied values -> RGB 0. */
        for (k = 0u; k < 4u; ++k) {
            rgba_words[k * 4u + 3u] = 0x00000000u;
        }
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&pb, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  out.size == 16u,
              "f32 premul alpha 0 preview");
        if (status == QW_PIXEL_OK && out.pixels != NULL) {
            for (k = 0u; k < 4u; ++k) {
                CHECK(out.pixels[k * 4u] == 0u &&
                          out.pixels[k * 4u + 1u] == 0u &&
                          out.pixels[k * 4u + 2u] == 0u &&
                          out.pixels[k * 4u + 3u] == 0u,
                      "f32 premul alpha 0 gives zero RGB/alpha");
            }
        }
        qwpixel_image_release(&out);
    }
    printf("native float boundaries: done\n");
}

static void test_integer_boundaries(void) {
    QwPixelNativePreviewOptions opt;
    QwPixelNativePreviewReport rep;
    QwPixelNativeDiagnostic diag;
    QwPixelImage out;
    QwPixelStatus status;

    /* 8-bit premul: A=0 -> RGB=0; P>A clamps to 255; round-half-up unpremul. */
    {
        static const uint8_t premul[16] = {
            0u, 0u, 0u, 0u,          /* A=0, P=0 */
            200u, 10u, 0u, 0u,       /* A=0, P!=0 -> RGB=0 */
            200u, 100u, 0u, 100u,    /* P>A -> clamp 255 */
            50u, 25u, 0u, 128u       /* ordinary */
        };
        QwPixelNativeBuffer b;
        qwpixel_native_buffer_init(&b);
        b.data = premul; b.byte_size = sizeof(premul);
        b.width = 4u; b.height = 1u; b.channel_count = 4u;
        b.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        b.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        b.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        b.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        b.sample_kind = QW_PIXEL_SAMPLE_UINT;
        b.container_bits = 8u; b.valid_bits = 8u;
        b.endian = QW_PIXEL_ENDIAN_NONE;
        b.plane_count = 1u;
        b.planes[0].offset = 0u; b.planes[0].stride = 16u;
        b.planes[0].height = 1u; b.planes[0].channels = 4u;
        b.alignment_bytes = 1u;
        b.color_space = QW_PIXEL_COLOR_SPACE_RGB;
        b.alpha_association = QW_PIXEL_ALPHA_PREMULTIPLIED;
        b.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = (uint32_t)LOSS_UNPREMUL;
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL && out.size == 16u,
              "premul alpha-zero preview");
        if (status == QW_PIXEL_OK && out.pixels != NULL) {
            static const uint8_t expected[16] = {
                0u, 0u, 0u, 0u,
                0u, 0u, 0u, 0u,
                255u, 255u, 0u, 100u,
                100u, 50u, 0u, 128u
            };
            CHECK(memcmp(out.pixels, expected, sizeof(expected)) == 0,
                  "premul alpha-zero/clamp bytes");
        }
        qwpixel_image_release(&out);
    }

    /* 10-bit LSB/MSB alignment with ignored unused bits. */
    {
        static const uint16_t values[4] = {0u, 341u, 682u, 1023u};
        static const uint8_t expected[16] = {
            0u, 0u, 0u, 255u, 85u, 85u, 85u, 255u,
            170u, 170u, 170u, 255u, 255u, 255u, 255u, 255u
        };
        uint16_t words[4];
        uint32_t k;
        for (k = 0u; k < 4u; ++k) {
            QwPixelNativeBuffer b;
            QwPixelBitAlignment align =
                k < 2u ? QW_PIXEL_BIT_ALIGNMENT_LSB : QW_PIXEL_BIT_ALIGNMENT_MSB;
            uint32_t i;
            for (i = 0u; i < 4u; ++i) {
                if (align == QW_PIXEL_BIT_ALIGNMENT_LSB) {
                    words[i] = (uint16_t)(values[i] | 0xFC00u);
                } else {
                    words[i] = (uint16_t)((values[i] << 6) | 0x003Fu);
                }
            }
            qwpixel_native_buffer_init(&b);
            b.data = (const uint8_t *)words; b.byte_size = sizeof(words);
            b.width = 4u; b.height = 1u; b.channel_count = 1u;
            b.channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
            b.sample_kind = QW_PIXEL_SAMPLE_UINT;
            b.container_bits = 16u; b.valid_bits = 10u;
            b.bit_alignment = align;
            b.endian = QW_PIXEL_ENDIAN_LITTLE;
            b.plane_count = 1u;
            b.planes[0].offset = 0u; b.planes[0].stride = 8u;
            b.planes[0].height = 1u; b.planes[0].channels = 1u;
            b.alignment_bytes = 2u;
            b.color_space = QW_PIXEL_COLOR_SPACE_GRAY;
            b.alpha_association = QW_PIXEL_ALPHA_NONE;
            b.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
            qwpixel_native_preview_options_init(&opt);
            opt.loss_allowance = (uint32_t)LOSS_PREC;
            qwpixel_native_preview_report_init(&rep);
            qwpixel_native_diagnostic_init(&diag);
            memset(&out, 0, sizeof(out));
            status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
            CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                      memcmp(out.pixels, expected, sizeof(expected)) == 0,
                  "10-bit LSB/MSB alignment masks unused bits");
            qwpixel_image_release(&out);
        }
    }

    /* Interleaved vs planar same-endian u16 RGBA (with row padding). */
    {
        static const uint16_t interleaved[16] = {
            0u, 65535u, 32768u, 65535u, 65535u, 0u, 0u, 32768u,
            32768u, 32768u, 32768u, 0u, 65535u, 65535u, 65535u, 65535u
        };
        uint8_t planar[48];
        static const uint8_t expected[16] = {
            0u, 255u, 128u, 255u, 255u, 0u, 0u, 128u,
            128u, 128u, 128u, 0u, 255u, 255u, 255u, 255u
        };
        QwPixelNativeBuffer ib;
        QwPixelNativeBuffer pb;
        uint32_t p, y;
        memset(planar, 0xEE, sizeof(planar));
        for (p = 0u; p < 4u; ++p) {
            for (y = 0u; y < 2u; ++y) {
                uint32_t x;
                for (x = 0u; x < 2u; ++x) {
                    uint16_t v = interleaved[(y * 2u + x) * 4u + p];
                    size_t off = (size_t)p * 12u + (size_t)y * 6u + (size_t)x * 2u;
                    planar[off] = (uint8_t)(v & 0xFFu);
                    planar[off + 1u] = (uint8_t)(v >> 8);
                }
            }
        }
        qwpixel_native_buffer_init(&ib);
        ib.data = (const uint8_t *)interleaved; ib.byte_size = sizeof(interleaved);
        ib.width = 2u; ib.height = 2u; ib.channel_count = 4u;
        ib.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        ib.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        ib.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        ib.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        ib.sample_kind = QW_PIXEL_SAMPLE_UINT;
        ib.container_bits = 16u; ib.valid_bits = 16u;
        ib.endian = QW_PIXEL_ENDIAN_LITTLE;
        ib.plane_count = 1u;
        ib.planes[0].offset = 0u; ib.planes[0].stride = 16u;
        ib.planes[0].height = 2u; ib.planes[0].channels = 4u;
        ib.alignment_bytes = 2u;
        ib.color_space = QW_PIXEL_COLOR_SPACE_RGB;
        ib.alpha_association = QW_PIXEL_ALPHA_STRAIGHT;
        ib.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;

        qwpixel_native_buffer_init(&pb);
        pb.data = planar; pb.byte_size = sizeof(planar);
        pb.width = 2u; pb.height = 2u; pb.channel_count = 4u;
        pb.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        pb.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        pb.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        pb.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        pb.sample_kind = QW_PIXEL_SAMPLE_UINT;
        pb.container_bits = 16u; pb.valid_bits = 16u;
        pb.endian = QW_PIXEL_ENDIAN_LITTLE;
        pb.plane_count = 4u;
        for (p = 0u; p < 4u; ++p) {
            pb.planes[p].offset = (uint64_t)p * 12u;
            pb.planes[p].stride = 6u;
            pb.planes[p].height = 2u;
            pb.planes[p].channels = 1u;
        }
        pb.alignment_bytes = 2u;
        pb.color_space = QW_PIXEL_COLOR_SPACE_RGB;
        pb.alpha_association = QW_PIXEL_ALPHA_STRAIGHT;
        pb.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
        qwpixel_native_preview_options_init(&opt);
        opt.loss_allowance = (uint32_t)LOSS_PREC;
        {
            QwPixelImage io, po;
            memset(&io, 0, sizeof(io));
            memset(&po, 0, sizeof(po));
            qwpixel_native_preview_report_init(&rep);
            qwpixel_native_diagnostic_init(&diag);
            status = qwpixel_native_preview(&ib, &io, &opt, &rep, &diag);
            CHECK(status == QW_PIXEL_OK && io.pixels != NULL &&
                      memcmp(io.pixels, expected, sizeof(expected)) == 0,
                  "interleaved u16 RGBA preview");
            qwpixel_native_preview_report_init(&rep);
            qwpixel_native_diagnostic_init(&diag);
            status = qwpixel_native_preview(&pb, &po, &opt, &rep, &diag);
            CHECK(status == QW_PIXEL_OK && po.pixels != NULL &&
                      memcmp(po.pixels, expected, sizeof(expected)) == 0,
                  "planar u16 RGBA preview equals interleaved");
            if (io.pixels != NULL && po.pixels != NULL) {
                CHECK(memcmp(io.pixels, po.pixels, sizeof(expected)) == 0,
                      "planar/interleaved identical");
            }
            qwpixel_image_release(&io);
            qwpixel_image_release(&po);
        }
    }

    /* Padding bytes are never interpreted (gray8_padded with 0xEE -> 0x00). */
    {
        const SampleSpec *s = find_sample("gray8_padded");
        uint8_t *raw;
        size_t raw_size = 0u;
        uint8_t *expected;
        size_t expected_size = 0u;
        raw = load_file("samples", s->name, ".raw", &raw_size);
        expected = load_file("samples", s->name, ".expected.rgba", &expected_size);
        CHECK(raw != NULL && expected != NULL, "padding fixtures");
        if (raw != NULL) {
            QwPixelNativeBuffer b;
            size_t y;
            for (y = 0u; y < 3u; ++y) {
                raw[y * 6u + 4u] = 0u;
                raw[y * 6u + 5u] = 0u;
            }
            build_sample(s, raw, raw_size, &b);
            qwpixel_native_preview_options_init(&opt);
            qwpixel_native_preview_report_init(&rep);
            qwpixel_native_diagnostic_init(&diag);
            memset(&out, 0, sizeof(out));
            status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
            CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                      memcmp(out.pixels, expected, expected_size) == 0,
                  "row padding ignored");
            qwpixel_image_release(&out);
        }
        free(raw); free(expected);
    }
    printf("native integer boundaries: done\n");
}

static void test_budget_cancel(void) {
    const SampleSpec *s = find_sample("rgba8_straight");
    uint8_t *raw;
    size_t raw_size = 0u;
    QwPixelNativeBuffer b;
    QwPixelNativePreviewOptions opt;
    QwPixelNativePreviewReport rep;
    QwPixelNativeDiagnostic diag;
    QwPixelImage out;
    QwPixelStatus status;
    CancelCtx ctx;

    raw = load_file("samples", s->name, ".raw", &raw_size);
    CHECK(raw != NULL, "budget fixture");
    if (raw == NULL) return;
    build_sample(s, raw, raw_size, &b);

    /* A huge but structurally representable layout (32768x32768 RGBA16 =
     * 8 GiB native range) must be validated with 64-bit size arithmetic and
     * refused by the default preview budget before allocation or any read. */
#if SIZE_MAX > 0xFFFFFFFFu
    {
        QwPixelNativeBuffer hb;
        QwPixelNativeDiagnostic hd;
        QwPixelStatus hs;
        qwpixel_native_buffer_init(&hb);
        hb.data = (const uint8_t *)gray_storage;
        hb.byte_size = (size_t)32768u * 32768u * 4u * 2u;
        hb.width = 32768u;
        hb.height = 32768u;
        hb.channel_count = 4u;
        hb.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        hb.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        hb.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        hb.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        hb.sample_kind = QW_PIXEL_SAMPLE_UINT;
        hb.container_bits = 16u;
        hb.valid_bits = 16u;
        hb.endian = QW_PIXEL_ENDIAN_LITTLE;
        hb.plane_count = 1u;
        hb.planes[0].offset = 0u;
        hb.planes[0].stride = (uint64_t)32768u * 4u * 2u;
        hb.planes[0].height = 32768u;
        hb.planes[0].channels = 4u;
        hb.alignment_bytes = 2u;
        hb.color_space = QW_PIXEL_COLOR_SPACE_RGB;
        hb.alpha_association = QW_PIXEL_ALPHA_STRAIGHT;
        hb.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
        qwpixel_native_diagnostic_init(&hd);
        hs = qwpixel_native_validate(&hb, &hd);
        CHECK(hs == QW_PIXEL_OK, "8 GiB 64-bit layout validates structurally");
        qwpixel_native_preview_options_init(&opt);
        qwpixel_native_preview_report_init(&rep);
        qwpixel_native_diagnostic_init(&hd);
        memset(&out, 0, sizeof(out));
        hs = qwpixel_native_preview(&hb, &out, &opt, &rep, &hd);
        CHECK(hs == QW_PIXEL_ERR_RESOURCE_LIMIT &&
                  hd.reason == QW_PIXEL_NATIVE_DIAG_BUDGET &&
                  out.pixels == NULL,
              "8 GiB output refused by budget before allocation/read");
    }
#endif

    qwpixel_native_preview_options_init(&opt);
    opt.max_pixels = 11u;
    expect_preview_fail(&b, &opt, QW_PIXEL_ERR_RESOURCE_LIMIT,
                        QW_PIXEL_NATIVE_DIAG_BUDGET, "max_pixels 11 < 12");
    qwpixel_native_preview_options_init(&opt);
    opt.max_bytes = 47u;
    expect_preview_fail(&b, &opt, QW_PIXEL_ERR_RESOURCE_LIMIT,
                        QW_PIXEL_NATIVE_DIAG_BUDGET, "max_bytes 47 < 48");

    qwpixel_native_preview_options_init(&opt);
    opt.max_pixels = 12u;
    opt.max_bytes = 48u;
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_OK && out.pixels != NULL && out.size == 48u,
          "exact pixel/byte budget succeeds");
    qwpixel_image_release(&out);

    /* Cancel at third poll (two allocation polls, then first row poll). */
    memset(&ctx, 0, sizeof(ctx));
    ctx.cancel_at = 3;
    qwpixel_native_preview_options_init(&opt);
    opt.cancel = cancel_cb;
    opt.cancel_context = &ctx;
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_ERR_CANCELLED &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_CANCELLED &&
              out.pixels == NULL && out.size == 0u,
          "cancel before row releases partial preview");
    /* Retry after cancellation with a clean callback succeeds and matches. */
    qwpixel_native_preview_options_init(&opt);
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_OK && out.pixels != NULL && out.size == 48u,
          "retry after cancel succeeds");
    qwpixel_image_release(&out);

    /* Cancel mid-row loop (fourth poll) also leaves zero output. */
    memset(&ctx, 0, sizeof(ctx));
    ctx.cancel_at = 4;
    qwpixel_native_preview_options_init(&opt);
    opt.cancel = cancel_cb;
    opt.cancel_context = &ctx;
    qwpixel_native_preview_report_init(&rep);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opt, &rep, &diag);
    CHECK(status == QW_PIXEL_ERR_CANCELLED &&
              diag.reason == QW_PIXEL_NATIVE_DIAG_CANCELLED &&
              out.pixels == NULL,
          "cancel mid-render leaves zero output");
    free(raw);
    printf("native budget/cancel boundaries: done\n");
}

static void test_old_abi_unchanged(void) {
    _Static_assert((int)QW_PIXEL_GRAY8 == 1, "GRAY8 ABI value");
    _Static_assert((int)QW_PIXEL_RGB24 == 2, "RGB24 ABI value");
    _Static_assert((int)QW_PIXEL_RGBA32 == 3, "RGBA32 ABI value");
    _Static_assert((int)QW_PIXEL_RGBA32_PREMUL == 4, "PREMUL ABI value");
    _Static_assert((int)QW_PIXEL_OK == 0, "OK ABI value");
    _Static_assert((int)QW_PIXEL_ERR_INVALID_ARGUMENT == -1, "invalid ABI");
    CHECK(qwpixel_abi_version() == QUIREWISE_PIXEL_ABI_VERSION,
          "legacy ABI version unchanged");
    CHECK(strcmp(qwpixel_version_string(), QUIREWISE_PIXEL_VERSION_STRING) == 0,
          "legacy version string unchanged");
    CHECK(qwpixel_format_channels(QW_PIXEL_GRAY8) == 1u &&
              qwpixel_format_channels(QW_PIXEL_RGB24) == 3u &&
              qwpixel_format_channels(QW_PIXEL_RGBA32) == 4u &&
              qwpixel_format_channels(QW_PIXEL_RGBA32_PREMUL) == 4u,
          "legacy format metadata unchanged");
    CHECK(qwpixel_format_has_alpha(QW_PIXEL_RGBA32) == 1 &&
              qwpixel_format_is_premultiplied(QW_PIXEL_RGBA32_PREMUL) == 1,
          "legacy alpha metadata unchanged");
    printf("legacy 8-bit ABI checks: done\n");
}

int main(void) {
    test_old_abi_unchanged();
    test_reference_samples();
    test_validation_boundaries();
    test_loss_policy_boundaries();
    test_float_boundaries();
    test_integer_boundaries();
    test_budget_cancel();
    if (failures != 0) {
        fprintf(stderr, "native_test: %d check(s) failed\n", failures);
        return 1;
    }
    printf("native_test passed\n");
    return 0;
}
