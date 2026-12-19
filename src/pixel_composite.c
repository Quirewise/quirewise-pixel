/* quirewise-pixel: exact integer Porter-Duff source-over compositing.
 *
 * The straight-destination formula is the exact integer form of the classic
 * source-over equation used by Image's WebP animation canvas
 * (image_decode.c:webp_blend_pixel), generalised to arbitrary formats,
 * offsets, a global opacity and premultiplied destinations.  All arithmetic
 * is unsigned integer with documented half-up rounding; no floating point is
 * used. */

#include "pixel_internal.h"

static void qw_decode_source(const uint8_t *sp, QwPixelFormat format,
                             uint32_t *r, uint32_t *g, uint32_t *b,
                             uint32_t *a) {
    switch (format) {
    case QW_PIXEL_GRAY8:
        *r = *g = *b = sp[0];
        *a = 255u;
        break;
    case QW_PIXEL_RGB24:
        *r = sp[0];
        *g = sp[1];
        *b = sp[2];
        *a = 255u;
        break;
    case QW_PIXEL_RGBA32:
        *r = sp[0];
        *g = sp[1];
        *b = sp[2];
        *a = sp[3];
        break;
    case QW_PIXEL_RGBA32_PREMUL:
        *a = sp[3];
        *r = qw_pixel_unpremul_byte(sp[0], *a);
        *g = qw_pixel_unpremul_byte(sp[1], *a);
        *b = qw_pixel_unpremul_byte(sp[2], *a);
        break;
    default:
        *r = *g = *b = 0u;
        *a = 0u;
        break;
    }
}

/* Blend one source pixel over one destination pixel in place.
 * opacity is in 1..255 (the caller maps 0 to the default 255). */
static void qw_composite_pixel(uint8_t *dp, QwPixelFormat dst_format,
                               const uint8_t *sp, QwPixelFormat src_format,
                               uint32_t opacity) {
    uint32_t sr;
    uint32_t sg;
    uint32_t sb;
    uint32_t sa;
    uint32_t sae;
    uint32_t sc[3];
    uint64_t out_a;
    qw_decode_source(sp, src_format, &sr, &sg, &sb, &sa);
    /* Effective source alpha: round-half-up(sa * opacity / 255). */
    sae = (2u * sa * opacity + 255u) / 510u;
    if (sae == 0u) {
        return; /* bit-exact destination */
    }
    switch (dst_format) {
    case QW_PIXEL_GRAY8: {
        uint32_t dc = dp[0];
        uint32_t gray = qw_pixel_luma(sr, sg, sb);
        uint32_t out =
            (2u * (sae * gray + (255u - sae) * dc) + 255u) / 510u;
        dp[0] = (uint8_t)out;
        break;
    }
    case QW_PIXEL_RGB24:
        sc[0] = sr;
        sc[1] = sg;
        sc[2] = sb;
        for (uint32_t c = 0; c < 3u; ++c) {
            uint32_t dc = dp[c];
            dp[c] = (uint8_t)((2u * (sae * sc[c] + (255u - sae) * dc) +
                               255u) /
                              510u);
        }
        break;
    case QW_PIXEL_RGBA32: {
        uint64_t d;
        uint32_t alpha_out;
        sc[0] = sr;
        sc[1] = sg;
        sc[2] = sb;
        d = (uint64_t)sae * 255u + (uint64_t)dp[3] * (255u - sae);
        if (d == 0u) {
            dp[0] = dp[1] = dp[2] = dp[3] = 0u;
            break;
        }
        alpha_out = (uint32_t)((d + 127u) / 255u);
        for (uint32_t c = 0; c < 3u; ++c) {
            uint64_t n = (uint64_t)sae * 255u * sc[c] +
                         (uint64_t)dp[3] * (255u - sae) * dp[c];
            dp[c] = (uint8_t)((2u * n + d) / (2u * d));
        }
        dp[3] = (uint8_t)alpha_out;
        break;
    }
    case QW_PIXEL_RGBA32_PREMUL: {
        uint32_t d_a = dp[3];
        uint32_t s_pre[3];
        sc[0] = sr;
        sc[1] = sg;
        sc[2] = sb;
        out_a = (uint64_t)sae +
                ((uint64_t)2u * d_a * (255u - sae) + 255u) / 510u;
        if (out_a > 255u) {
            out_a = 255u;
        }
        for (uint32_t c = 0; c < 3u; ++c) {
            uint64_t term;
            uint64_t out_p;
            s_pre[c] = qw_pixel_premul_byte(sc[c], sae);
            term = ((uint64_t)2u * dp[c] * (255u - sae) + 255u) / 510u;
            out_p = (uint64_t)s_pre[c] + term;
            if (out_p > out_a) {
                out_p = out_a;
            }
            if (out_p > 255u) {
                out_p = 255u;
            }
            dp[c] = (uint8_t)out_p;
        }
        dp[3] = (uint8_t)out_a;
        break;
    }
    default:
        break;
    }
}

QwPixelStatus qwpixel_composite(QwPixelImage *dst, const QwPixelImage *src,
                                int32_t x, int32_t y,
                                const QwPixelCompositeOptions *options) {
    uint32_t opacity = 255u;
    QwPixelCancelFn cancel = NULL;
    void *cancel_context = NULL;
    size_t dst_channels;
    size_t src_channels;
    size_t active;
    int64_t x_start;
    int64_t x_end;
    int64_t y_start;
    int64_t y_end;
    size_t row;
    if (!qw_pixel_image_ok(dst) || !qw_pixel_image_ok(src)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (options != NULL) {
        if (options->struct_size != 0u &&
            options->struct_size != sizeof(*options)) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if (options->opacity != 0u) {
            opacity = options->opacity;
        }
        cancel = options->cancel;
        cancel_context = options->cancel_context;
    }
    if (qw_pixel_overlap(dst->pixels, dst->size, src->pixels, src->size)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    x_start = (int64_t)x;
    x_end = x_start + (int64_t)src->width;
    y_start = (int64_t)y;
    y_end = y_start + (int64_t)src->height;
    if (x_start < 0) {
        x_start = 0;
    }
    if (x_end > (int64_t)dst->width) {
        x_end = (int64_t)dst->width;
    }
    if (y_start < 0) {
        y_start = 0;
    }
    if (y_end > (int64_t)dst->height) {
        y_end = (int64_t)dst->height;
    }
    dst_channels = (size_t)qw_pixel_channels(dst->format);
    src_channels = (size_t)qw_pixel_channels(src->format);
    active = (size_t)dst->width * dst_channels;
    for (row = 0; row < (size_t)dst->height; ++row) {
        uint8_t *dst_row;
        int64_t sy;
        int64_t col;
        if (cancel != NULL && cancel(cancel_context) != 0) {
            return QW_PIXEL_ERR_CANCELLED;
        }
        dst_row = dst->pixels + row * dst->stride;
        qw_pixel_zero_padding(dst_row, active, dst->stride);
        if ((int64_t)row < y_start || (int64_t)row >= y_end ||
            x_start >= x_end) {
            continue;
        }
        sy = (int64_t)row - (int64_t)y;
        {
            const uint8_t *src_row = src->pixels + (size_t)sy * src->stride;
            for (col = x_start; col < x_end; ++col) {
                int64_t sx = col - (int64_t)x;
                qw_composite_pixel(
                    dst_row + (size_t)col * dst_channels,
                    dst->format,
                    src_row + (size_t)sx * src_channels,
                    src->format, opacity);
            }
        }
    }
    return QW_PIXEL_OK;
}
