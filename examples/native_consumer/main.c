/* Quirewise Pixel native-view consumer example.
 *
 * This file includes only installed public headers
 * <quirewise/pixel/native.h> + <quirewise/pixel/pixel.h> and is built in a
 * separate project through find_package(QuirewisePixel CONFIG REQUIRED), i.e.
 * against an installed prefix with no source-tree fallback.  It demonstrates:
 *   - explicit loss refusal vs authorization for a 10-bit LSB-aligned gray view;
 *   - preview RGBA8 is a separate owned image and native bytes stay untouched;
 *   - structural validation diagnostics (stride < row bytes). */

#include <quirewise/pixel/native.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);    \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static void init_gray10(QwPixelNativeBuffer *b, const uint16_t *words) {
    qwpixel_native_buffer_init(b);
    b->data = (const uint8_t *)words;
    b->byte_size = 4u * 2u;
    b->width = 4u;
    b->height = 1u;
    b->channel_count = 1u;
    b->channel_roles[0] = QW_PIXEL_CHANNEL_GRAY;
    b->sample_kind = QW_PIXEL_SAMPLE_UINT;
    b->container_bits = 16u;
    b->valid_bits = 10u;
    b->bit_alignment = QW_PIXEL_BIT_ALIGNMENT_LSB;
    b->endian = QW_PIXEL_ENDIAN_LITTLE;
    b->plane_count = 1u;
    b->planes[0].offset = 0u;
    b->planes[0].stride = 8u;
    b->planes[0].height = 1u;
    b->planes[0].channels = 1u;
    b->alignment_bytes = 2u;
    b->color_space = QW_PIXEL_COLOR_SPACE_GRAY;
    b->alpha_association = QW_PIXEL_ALPHA_NONE;
    b->ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
}

int main(void) {
    /* 10-bit values 0, 341, 682, 1023 stored LSB in u16 with garbage upper
     * bits that must be ignored. */
    uint16_t words[4] = {
        (uint16_t)(0xFC00u | 0u), (uint16_t)(0xFC00u | 341u),
        (uint16_t)(0xFC00u | 682u), (uint16_t)(0xFC00u | 1023u)
    };
    uint16_t snapshot[4];
    static const uint8_t expected[16] = {
        0u, 0u, 0u, 255u, 85u, 85u, 85u, 255u,
        170u, 170u, 170u, 255u, 255u, 255u, 255u, 255u
    };
    QwPixelNativeBuffer b;
    QwPixelNativePreviewOptions opts;
    QwPixelNativePreviewReport report;
    QwPixelNativeDiagnostic diag;
    QwPixelImage out;
    QwPixelStatus status;

    printf("quirewise-pixel native consumer: %s abi=%u\n",
           qwpixel_version_string(), (unsigned)qwpixel_abi_version());
    memcpy(snapshot, words, sizeof(words));
    init_gray10(&b, words);

    /* Lossless-only allowance: 10-bit precision reduction must be refused. */
    qwpixel_native_preview_options_init(&opts);
    opts.loss_allowance = 0u;
    qwpixel_native_preview_report_init(&report);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opts, &report, &diag);
    CHECK(status == QW_PIXEL_ERR_UNSUPPORTED,
          "10-bit preview refused without loss allowance");
    CHECK(diag.reason == QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED,
          "loss refusal diagnostic reason");
    CHECK(report.loss_flags == (uint32_t)QW_PIXEL_NATIVE_LOSS_PRECISION,
          "loss report carries PRECISION");
    CHECK(out.pixels == NULL && out.size == 0u,
          "refused preview publishes no pixels");

    /* Authorize the documented integer precision loss; preview is separate. */
    opts.loss_allowance = (uint32_t)QW_PIXEL_NATIVE_LOSS_PRECISION;
    qwpixel_native_preview_report_init(&report);
    qwpixel_native_diagnostic_init(&diag);
    memset(&out, 0, sizeof(out));
    status = qwpixel_native_preview(&b, &out, &opts, &report, &diag);
    CHECK(status == QW_PIXEL_OK && out.pixels != NULL,
          "10-bit preview succeeds with explicit precision loss");
    CHECK(out.format == QW_PIXEL_RGBA32 && out.width == 4u &&
              out.height == 1u && out.size == 16u,
          "preview layout");
    if (out.pixels != NULL) {
        CHECK(memcmp(out.pixels, expected, sizeof(expected)) == 0,
              "10-bit LSB preview bytes");
    }
    CHECK(report.loss_flags == (uint32_t)QW_PIXEL_NATIVE_LOSS_PRECISION &&
              report.source_valid_bits == 10u,
          "preview report");
    CHECK(memcmp(snapshot, words, sizeof(words)) == 0,
          "native bytes untouched by preview");
    qwpixel_image_release(&out);

    /* Structural diagnostic: stride smaller than row bytes. */
    {
        QwPixelNativeBuffer bad = b;
        bad.planes[0].stride = 6u;
        qwpixel_native_diagnostic_init(&diag);
        status = qwpixel_native_validate(&bad, &diag);
        CHECK(status == QW_PIXEL_ERR_INVALID_ARGUMENT,
              "short stride rejected");
        CHECK(diag.reason == QW_PIXEL_NATIVE_DIAG_STRIDE,
              "short stride diagnostic reason");
        printf("validation refusal: status=%d reason=%s detail=%s\n",
               (int)status,
               qwpixel_native_diagnostic_reason_name(diag.reason),
               diag.detail != NULL ? diag.detail : "");
    }

    /* A plain 8-bit straight RGBA view has zero loss and needs no allowance. */
    {
        static const uint8_t rgba[4] = {1u, 2u, 3u, 4u};
        QwPixelNativeBuffer cb;
        qwpixel_native_buffer_init(&cb);
        cb.data = rgba; cb.byte_size = sizeof(rgba);
        cb.width = 1u; cb.height = 1u; cb.channel_count = 4u;
        cb.channel_roles[0] = QW_PIXEL_CHANNEL_RED;
        cb.channel_roles[1] = QW_PIXEL_CHANNEL_GREEN;
        cb.channel_roles[2] = QW_PIXEL_CHANNEL_BLUE;
        cb.channel_roles[3] = QW_PIXEL_CHANNEL_ALPHA;
        cb.sample_kind = QW_PIXEL_SAMPLE_UINT;
        cb.container_bits = 8u; cb.valid_bits = 8u;
        cb.endian = QW_PIXEL_ENDIAN_NONE;
        cb.plane_count = 1u;
        cb.planes[0].offset = 0u; cb.planes[0].stride = 4u;
        cb.planes[0].height = 1u; cb.planes[0].channels = 4u;
        cb.alignment_bytes = 1u;
        cb.color_space = QW_PIXEL_COLOR_SPACE_RGB;
        cb.alpha_association = QW_PIXEL_ALPHA_STRAIGHT;
        cb.ownership = QW_PIXEL_NATIVE_OWNERSHIP_BORROWED;
        qwpixel_native_preview_options_init(&opts);
        qwpixel_native_preview_report_init(&report);
        qwpixel_native_diagnostic_init(&diag);
        memset(&out, 0, sizeof(out));
        status = qwpixel_native_preview(&cb, &out, &opts, &report, &diag);
        CHECK(status == QW_PIXEL_OK && out.pixels != NULL &&
                  out.size == 4u && memcmp(out.pixels, rgba, 4u) == 0 &&
                  report.loss_flags == 0u,
              "8-bit straight RGBA has zero loss");
        qwpixel_image_release(&out);
    }

    if (failures != 0) {
        fprintf(stderr, "native consumer: %d failure(s)\n", failures);
        return 1;
    }
    printf("native consumer passed\n");
    return 0;
}
