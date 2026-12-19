/* quirewise-pixel: affine resampling (nearest, bilinear, area/coverage).
 *
 * Filtering is done in premultiplied colour space: every sample contributes
 * colour * alpha and alpha, and straight output divides the accumulated
 * colour by the accumulated alpha.  A fully transparent sample therefore
 * never tints its neighbours, regardless of its stored RGB bytes.  The
 * area/coverage path follows the generic geometry used by the first-party
 * PDF raster resampler's raster/src/pdf_resample.c (exact box for
 * axis-aligned transforms, adaptive
 * bilinear supersampling for rotated/sheared transforms), without any PDF
 * mask, decode-array, CMYK or bilevel handling.
 *
 * Pure C11: only double arithmetic (+ - * /) and integer comparisons are
 * used; no libm function is required. */

#include "pixel_internal.h"

typedef struct QwAcc {
    double c[3]; /* premultiplied colour, 0..1 scale */
    double a;    /* accumulated alpha */
} QwAcc;

typedef struct QwAxisPart {
    double lo;
    double hi;
    int inside;
    size_t index; /* border index for an outside part */
} QwAxisPart;

static double qw_abs(double v) {
    return v < 0.0 ? -v : v;
}

static double qw_at_least(double v, double low) {
    return v > low ? v : low;
}

static double qw_at_most(double v, double high) {
    return v < high ? v : high;
}

static int64_t qw_floor_int(double v) {
    int64_t i = (int64_t)v;
    if ((double)i > v) {
        i -= 1;
    }
    return i;
}

/* ceil(hypot(a, b)) clamped to [1, 16], computed without libm. */
static size_t qw_supersample_count(double a, double b) {
    double len2 = a * a + b * b;
    int n;
    for (n = 1; n < 16; ++n) {
        if ((double)n * (double)n >= len2) {
            return (size_t)n;
        }
    }
    return 16u;
}

static void qw_add_sample(QwAcc *acc, const uint8_t *px, QwPixelFormat format,
                          double weight) {
    double r;
    double g;
    double b;
    double a;
    switch (format) {
    case QW_PIXEL_GRAY8:
        r = g = b = (double)px[0] / 255.0;
        a = 1.0;
        break;
    case QW_PIXEL_RGB24:
        r = (double)px[0] / 255.0;
        g = (double)px[1] / 255.0;
        b = (double)px[2] / 255.0;
        a = 1.0;
        break;
    case QW_PIXEL_RGBA32:
        a = (double)px[3] / 255.0;
        r = (double)px[0] / 255.0 * a;
        g = (double)px[1] / 255.0 * a;
        b = (double)px[2] / 255.0 * a;
        break;
    case QW_PIXEL_RGBA32_PREMUL:
        a = (double)px[3] / 255.0;
        r = (double)px[0] / 255.0;
        g = (double)px[1] / 255.0;
        b = (double)px[2] / 255.0;
        break;
    default:
        return;
    }
    acc->c[0] += weight * r;
    acc->c[1] += weight * g;
    acc->c[2] += weight * b;
    acc->a += weight * a;
}

/* Add one point-bilinear sample at source continuous coordinate (sx, sy).
 * For EDGE_TRANSPARENT a centre outside [0,W)x[0,H) adds nothing; the caller
 * still counts its weight in the total, so alpha becomes the covered
 * fraction.  For EDGE_CLAMP the position clamps to the image and the sample
 * always contributes full weight.  Inside the image, neighbour indices clamp
 * to the border (edge replication for the bilinear kernel). */
static void qw_add_bilinear(QwAcc *acc, const QwPixelImage *src, double sx,
                            double sy, QwPixelEdgeMode edge) {
    const uint32_t w = src->width;
    const uint32_t h = src->height;
    const size_t channels = (size_t)qw_pixel_channels(src->format);
    int64_t x0;
    int64_t y0;
    size_t xa;
    size_t xb;
    size_t ya;
    size_t yb;
    double fx;
    double fy;
    double tx;
    double ty;
    const uint8_t *row0;
    const uint8_t *row1;
    if (edge == QW_PIXEL_EDGE_TRANSPARENT) {
        if (!(sx >= 0.0 && sx < (double)w && sy >= 0.0 && sy < (double)h)) {
            return;
        }
        fx = sx - 0.5;
        fy = sy - 0.5;
    } else {
        if (!(sx > 0.0)) {
            sx = 0.0;
        } else if (sx > (double)w) {
            sx = (double)w;
        }
        if (!(sy > 0.0)) {
            sy = 0.0;
        } else if (sy > (double)h) {
            sy = (double)h;
        }
        fx = sx - 0.5;
        fy = sy - 0.5;
        if (!(fx > 0.0)) {
            fx = 0.0;
        } else if (fx > (double)(w - 1u)) {
            fx = (double)(w - 1u);
        }
        if (!(fy > 0.0)) {
            fy = 0.0;
        } else if (fy > (double)(h - 1u)) {
            fy = (double)(h - 1u);
        }
    }
    x0 = qw_floor_int(fx);
    y0 = qw_floor_int(fy);
    tx = fx - (double)x0;
    ty = fy - (double)y0;
    xa = x0 < 0 ? 0u : (x0 >= (int64_t)w ? (size_t)w - 1u : (size_t)x0);
    xb = x0 + 1 < 0 ? 0u
                    : (x0 + 1 >= (int64_t)w ? (size_t)w - 1u
                                            : (size_t)(x0 + 1));
    ya = y0 < 0 ? 0u : (y0 >= (int64_t)h ? (size_t)h - 1u : (size_t)y0);
    yb = y0 + 1 < 0 ? 0u
                    : (y0 + 1 >= (int64_t)h ? (size_t)h - 1u
                                            : (size_t)(y0 + 1));
    row0 = src->pixels + ya * src->stride;
    row1 = src->pixels + yb * src->stride;
    qw_add_sample(acc, row0 + xa * channels, src->format,
                  (1.0 - tx) * (1.0 - ty));
    qw_add_sample(acc, row0 + xb * channels, src->format, tx * (1.0 - ty));
    qw_add_sample(acc, row1 + xa * channels, src->format,
                  (1.0 - tx) * ty);
    qw_add_sample(acc, row1 + xb * channels, src->format, tx * ty);
}

/* Build the up to three axis intervals of a box footprint:
 *   EDGE_TRANSPARENT: the in-image intersection only;
 *   EDGE_CLAMP:       left/right (or top/bottom) outside parts mapped to
 *                     border index 0 or limit-1, plus the in-image part. */
static int qw_build_axis_parts(QwAxisPart parts[3], double lo, double hi,
                               double limit, QwPixelEdgeMode edge) {
    int n = 0;
    double a;
    double b;
    if (edge == QW_PIXEL_EDGE_TRANSPARENT) {
        a = qw_at_least(lo, 0.0);
        b = qw_at_most(hi, limit);
        if (b > a) {
            parts[n].lo = a;
            parts[n].hi = b;
            parts[n].inside = 1;
            parts[n].index = 0u;
            ++n;
        }
        return n;
    }
    a = lo;
    b = qw_at_most(hi, 0.0);
    if (b > a) {
        parts[n].lo = a;
        parts[n].hi = b;
        parts[n].inside = 0;
        parts[n].index = 0u;
        ++n;
    }
    a = qw_at_least(lo, 0.0);
    b = qw_at_most(hi, limit);
    if (b > a) {
        parts[n].lo = a;
        parts[n].hi = b;
        parts[n].inside = 1;
        parts[n].index = 0u;
        ++n;
    }
    a = qw_at_least(lo, limit);
    b = hi;
    if (b > a) {
        parts[n].lo = a;
        parts[n].hi = b;
        parts[n].inside = 0;
        parts[n].index = (size_t)limit - 1u;
        ++n;
    }
    return n;
}

static void qw_add_region(QwAcc *acc, const QwPixelImage *src,
                          const QwAxisPart *xp, const QwAxisPart *yp) {
    const size_t channels = (size_t)qw_pixel_channels(src->format);
    size_t xx;
    size_t yy;
    size_t xs;
    size_t xe;
    size_t ys;
    size_t ye;
    double wx;
    double wy;
    if (!xp->inside && !yp->inside) {
        qw_add_sample(acc,
                      src->pixels + yp->index * src->stride +
                          xp->index * channels,
                      src->format, (xp->hi - xp->lo) * (yp->hi - yp->lo));
        return;
    }
    if (!yp->inside) {
        xs = (size_t)xp->lo;
        xe = (size_t)xp->hi;
        if ((double)xe < xp->hi) {
            ++xe;
        }
        for (xx = xs; xx < xe; ++xx) {
            wx = qw_at_most((double)(xx + 1u), xp->hi) -
                 qw_at_least((double)xx, xp->lo);
            if (wx > 0.0) {
                qw_add_sample(acc,
                              src->pixels + yp->index * src->stride +
                                  xx * channels,
                              src->format, wx * (yp->hi - yp->lo));
            }
        }
        return;
    }
    if (!xp->inside) {
        ys = (size_t)yp->lo;
        ye = (size_t)yp->hi;
        if ((double)ye < yp->hi) {
            ++ye;
        }
        for (yy = ys; yy < ye; ++yy) {
            wy = qw_at_most((double)(yy + 1u), yp->hi) -
                 qw_at_least((double)yy, yp->lo);
            if (wy > 0.0) {
                qw_add_sample(acc,
                              src->pixels + yy * src->stride +
                                  xp->index * channels,
                              src->format, wy * (xp->hi - xp->lo));
            }
        }
        return;
    }
    ys = (size_t)yp->lo;
    ye = (size_t)yp->hi;
    if ((double)ye < yp->hi) {
        ++ye;
    }
    xs = (size_t)xp->lo;
    xe = (size_t)xp->hi;
    if ((double)xe < xp->hi) {
        ++xe;
    }
    for (yy = ys; yy < ye; ++yy) {
        const uint8_t *row = src->pixels + yy * src->stride;
        wy = qw_at_most((double)(yy + 1u), yp->hi) -
             qw_at_least((double)yy, yp->lo);
        if (!(wy > 0.0)) {
            continue;
        }
        for (xx = xs; xx < xe; ++xx) {
            wx = qw_at_most((double)(xx + 1u), xp->hi) -
                 qw_at_least((double)xx, xp->lo);
            if (wx > 0.0) {
                qw_add_sample(acc, row + xx * channels, src->format,
                              wx * wy);
            }
        }
    }
}

/* Exact box average over an axis-aligned source footprint.  total is the
 * full footprint area (in source pixels), including any part outside the
 * image; covered samples add their alpha/colour with their overlap weight. */
static void qw_accumulate_box(QwAcc *acc, const QwPixelImage *src, double sx,
                              double sy, double half_w, double half_h,
                              QwPixelEdgeMode edge, double *total) {
    QwAxisPart xp[3];
    QwAxisPart yp[3];
    int nxp;
    int nyp;
    int i;
    int j;
    double x0 = sx - half_w;
    double x1 = sx + half_w;
    double y0 = sy - half_h;
    double y1 = sy + half_h;
    *total = (2.0 * half_w) * (2.0 * half_h);
    if (!(*total > 0.0)) {
        return;
    }
    nxp = qw_build_axis_parts(xp, x0, x1, (double)src->width, edge);
    nyp = qw_build_axis_parts(yp, y0, y1, (double)src->height, edge);
    for (j = 0; j < nyp; ++j) {
        for (i = 0; i < nxp; ++i) {
            qw_add_region(acc, src, &xp[i], &yp[j]);
        }
    }
}

/* Rotated/sheared AREA: adaptive bilinear supersampling of the destination
 * pixel footprint.  total = nx * ny; each sub-sample has weight 1. */
static void qw_accumulate_subsampled(QwAcc *acc, const QwPixelImage *src,
                                     double sx, double sy,
                                     const QwPixelAffine *m, double half_w,
                                     double half_h, QwPixelEdgeMode edge,
                                     double *total) {
    size_t nx = qw_supersample_count(m->m00, m->m10);
    size_t ny = qw_supersample_count(m->m01, m->m11);
    size_t i;
    size_t j;
    if (sx < half_w || sx > (double)src->width - half_w || sy < half_h ||
        sy > (double)src->height - half_h) {
        if (nx < 4u) {
            nx = 4u;
        }
        if (ny < 4u) {
            ny = 4u;
        }
    }
    *total = (double)(nx * ny);
    for (j = 0; j < ny; ++j) {
        double oy = ((double)j + 0.5) / (double)ny - 0.5;
        for (i = 0; i < nx; ++i) {
            double ox = ((double)i + 0.5) / (double)nx - 0.5;
            double px = sx + ox * m->m00 + oy * m->m01;
            double py = sy + ox * m->m10 + oy * m->m11;
            qw_add_bilinear(acc, src, px, py, edge);
        }
    }
}

static void qw_write_zero_pixel(uint8_t *dp, QwPixelFormat format) {
    uint32_t channels = qw_pixel_channels(format);
    uint32_t c;
    for (c = 0; c < channels; ++c) {
        dp[c] = 0u;
    }
}

static void qw_encode_sample(uint8_t *dp, QwPixelFormat format,
                             const QwAcc *acc, double total) {
    uint8_t alpha;
    uint8_t ch[3];
    uint32_t c;
    if (total > 0.0) {
        alpha = qw_pixel_round_byte(255.0 * acc->a / total);
    } else {
        alpha = 0u;
    }
    for (c = 0; c < 3u; ++c) {
        if (acc->a > 0.0) {
            ch[c] = qw_pixel_round_byte(255.0 * acc->c[c] / acc->a);
        } else {
            ch[c] = 0u;
        }
    }
    switch (format) {
    case QW_PIXEL_GRAY8:
        dp[0] = (uint8_t)qw_pixel_luma(ch[0], ch[1], ch[2]);
        break;
    case QW_PIXEL_RGB24:
        dp[0] = ch[0];
        dp[1] = ch[1];
        dp[2] = ch[2];
        break;
    case QW_PIXEL_RGBA32:
        dp[0] = ch[0];
        dp[1] = ch[1];
        dp[2] = ch[2];
        dp[3] = alpha;
        break;
    case QW_PIXEL_RGBA32_PREMUL:
        for (c = 0; c < 3u; ++c) {
            uint8_t p = 0u;
            if (total > 0.0) {
                p = qw_pixel_round_byte(255.0 * acc->c[c] / total);
            }
            if (p > alpha) {
                p = alpha;
            }
            dp[c] = p;
        }
        dp[3] = alpha;
        break;
    default:
        break;
    }
}

/* Nearest-neighbour output: an exact pixel conversion for in-bounds samples,
 * transparent black (or zero) for an out-of-bounds sample under
 * EDGE_TRANSPARENT, and a border pixel under EDGE_CLAMP. */
static void qw_nearest_pixel_to(uint8_t *dp, QwPixelFormat dst_format,
                                const QwPixelImage *src, double sx, double sy,
                                QwPixelEdgeMode edge) {
    uint32_t ix;
    uint32_t iy;
    const size_t src_channels = (size_t)qw_pixel_channels(src->format);
    int inside = sx >= 0.0 && sx < (double)src->width && sy >= 0.0 &&
                 sy < (double)src->height;
    if (!inside) {
        if (edge == QW_PIXEL_EDGE_TRANSPARENT || !(sx == sx) || !(sy == sy)) {
            qw_write_zero_pixel(dp, dst_format);
            return;
        }
        if (!(sx > 0.0)) {
            ix = 0u;
        } else if (sx >= (double)src->width) {
            ix = src->width - 1u;
        } else {
            ix = (uint32_t)sx;
        }
        if (!(sy > 0.0)) {
            iy = 0u;
        } else if (sy >= (double)src->height) {
            iy = src->height - 1u;
        } else {
            iy = (uint32_t)sy;
        }
    } else if (edge == QW_PIXEL_EDGE_CLAMP) {
        ix = (uint32_t)sx;
        iy = (uint32_t)sy;
    } else {
        ix = (uint32_t)sx;
        iy = (uint32_t)sy;
    }
    qw_pixel_convert_pixel(
        src->pixels + (size_t)iy * src->stride + (size_t)ix * src_channels,
        src->format, dp, dst_format);
}

QwPixelStatus qwpixel_sample_affine(const QwPixelImage *src,
                                    QwPixelImage *dst,
                                    const QwPixelAffine *affine,
                                    const QwPixelSampleOptions *options) {
    QwPixelSampleMode mode = QW_PIXEL_SAMPLE_AREA;
    QwPixelEdgeMode edge = QW_PIXEL_EDGE_CLAMP;
    QwPixelCancelFn cancel = NULL;
    void *cancel_context = NULL;
    size_t max_pixels = QW_PIXEL_DEFAULT_MAX_PIXELS;
    size_t max_bytes;
    size_t pixels;
    size_t channels;
    size_t active;
    size_t x;
    size_t y;
    int aligned;
    double half_w;
    double half_h;
    if (!qw_pixel_image_ok(src) || !qw_pixel_image_ok(dst) ||
        affine == NULL) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (options != NULL) {
        if (options->struct_size != 0u &&
            options->struct_size != sizeof(*options)) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if (options->mode != QW_PIXEL_SAMPLE_DEFAULT &&
            options->mode != QW_PIXEL_SAMPLE_NEAREST &&
            options->mode != QW_PIXEL_SAMPLE_BILINEAR &&
            options->mode != QW_PIXEL_SAMPLE_AREA) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if (options->edge != QW_PIXEL_EDGE_DEFAULT &&
            options->edge != QW_PIXEL_EDGE_CLAMP &&
            options->edge != QW_PIXEL_EDGE_TRANSPARENT) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        mode = options->mode == QW_PIXEL_SAMPLE_DEFAULT
                   ? QW_PIXEL_SAMPLE_AREA
                   : options->mode;
        edge = options->edge == QW_PIXEL_EDGE_DEFAULT
                   ? QW_PIXEL_EDGE_CLAMP
                   : options->edge;
        max_pixels = qw_pixel_effective_max_pixels(options->max_pixels);
        max_bytes =
            qw_pixel_effective_max_bytes(options->max_bytes, max_pixels);
        cancel = options->cancel;
        cancel_context = options->cancel_context;
    } else {
        max_bytes =
            qw_pixel_effective_max_bytes(0u, max_pixels);
    }
    if (!qw_pixel_matrix_finite(affine)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (qw_pixel_has_alpha(src->format) && !qw_pixel_has_alpha(dst->format)) {
        return QW_PIXEL_ERR_UNSUPPORTED;
    }
    if (qw_pixel_overlap(src->pixels, src->size, dst->pixels, dst->size)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    pixels = (size_t)dst->width * (size_t)dst->height;
    if (pixels > max_pixels || dst->size > max_bytes) {
        return QW_PIXEL_ERR_RESOURCE_LIMIT;
    }
    aligned = (affine->m01 == 0.0 && affine->m10 == 0.0) ||
              (affine->m00 == 0.0 && affine->m11 == 0.0);
    half_w = 0.5 * (qw_abs(affine->m00) + qw_abs(affine->m01));
    half_h = 0.5 * (qw_abs(affine->m10) + qw_abs(affine->m11));
    channels = (size_t)qw_pixel_channels(dst->format);
    active = (size_t)dst->width * channels;
    for (y = 0; y < (size_t)dst->height; ++y) {
        uint8_t *dst_row;
        double dy;
        if (cancel != NULL && cancel(cancel_context) != 0) {
            return QW_PIXEL_ERR_CANCELLED;
        }
        dst_row = dst->pixels + y * dst->stride;
        dy = (double)y + 0.5;
        for (x = 0; x < (size_t)dst->width; ++x) {
            double dx = (double)x + 0.5;
            double sx = affine->m00 * dx + affine->m01 * dy + affine->m02;
            double sy = affine->m10 * dx + affine->m11 * dy + affine->m12;
            uint8_t *dp = dst_row + x * channels;
            if (mode == QW_PIXEL_SAMPLE_NEAREST) {
                qw_nearest_pixel_to(dp, dst->format, src, sx, sy, edge);
            } else {
                QwAcc acc;
                double total = 0.0;
                acc.c[0] = 0.0;
                acc.c[1] = 0.0;
                acc.c[2] = 0.0;
                acc.a = 0.0;
                if (mode == QW_PIXEL_SAMPLE_BILINEAR) {
                    qw_add_bilinear(&acc, src, sx, sy, edge);
                    total = 1.0;
                } else if (aligned) {
                    qw_accumulate_box(&acc, src, sx, sy, half_w, half_h,
                                      edge, &total);
                } else {
                    qw_accumulate_subsampled(&acc, src, sx, sy, affine,
                                             half_w, half_h, edge, &total);
                }
                qw_encode_sample(dp, dst->format, &acc, total);
            }
        }
        qw_pixel_zero_padding(dst_row, active, dst->stride);
    }
    return QW_PIXEL_OK;
}
