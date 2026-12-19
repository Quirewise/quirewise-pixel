/* quirewise-pixel: core pixel algorithms.
 *
 * Version/status, format and layout validation, allocation, integer pixel
 * conversion, premultiplied alpha, planar pack/unpack, crop and the small
 * shared helpers used by the sampling and compositing units.  Pure C11; no
 * external dependency beyond the C standard library. */

#include "pixel_internal.h"

/* ------------------------------------------------------------------------- */
/* Version, status and format metadata                                       */
/* ------------------------------------------------------------------------- */

uint32_t qwpixel_abi_version(void) {
    return QUIREWISE_PIXEL_ABI_VERSION;
}

const char *qwpixel_version_string(void) {
    return QUIREWISE_PIXEL_VERSION_STRING;
}

const char *qwpixel_status_name(QwPixelStatus status) {
    switch (status) {
    case QW_PIXEL_OK:
        return "OK";
    case QW_PIXEL_ERR_INVALID_ARGUMENT:
        return "INVALID_ARGUMENT";
    case QW_PIXEL_ERR_OUT_OF_MEMORY:
        return "OUT_OF_MEMORY";
    case QW_PIXEL_ERR_UNSUPPORTED:
        return "UNSUPPORTED";
    case QW_PIXEL_ERR_RESOURCE_LIMIT:
        return "RESOURCE_LIMIT";
    case QW_PIXEL_ERR_CANCELLED:
        return "CANCELLED";
    case QW_PIXEL_ERR_INTERNAL:
        return "INTERNAL";
    default:
        return "UNKNOWN";
    }
}

uint32_t qw_pixel_channels(QwPixelFormat format) {
    switch (format) {
    case QW_PIXEL_GRAY8:
        return 1u;
    case QW_PIXEL_RGB24:
        return 3u;
    case QW_PIXEL_RGBA32:
    case QW_PIXEL_RGBA32_PREMUL:
        return 4u;
    default:
        return 0u;
    }
}

uint32_t qwpixel_format_channels(QwPixelFormat format) {
    return qw_pixel_channels(format);
}

int qw_pixel_has_alpha(QwPixelFormat format) {
    return format == QW_PIXEL_RGBA32 || format == QW_PIXEL_RGBA32_PREMUL;
}

int qwpixel_format_has_alpha(QwPixelFormat format) {
    return qw_pixel_has_alpha(format);
}

int qwpixel_format_is_premultiplied(QwPixelFormat format) {
    return format == QW_PIXEL_RGBA32_PREMUL;
}

/* ------------------------------------------------------------------------- */
/* Integer helpers and layout validation                                     */
/* ------------------------------------------------------------------------- */

uint8_t qw_pixel_premul_byte(uint32_t c, uint32_t a) {
    return (uint8_t)((c * a + 127u) / 255u);
}

uint8_t qw_pixel_unpremul_byte(uint32_t p, uint32_t a) {
    uint32_t value;
    if (a == 0u) {
        return 0u;
    }
    value = (p * 255u + a / 2u) / a;
    return (uint8_t)(value > 255u ? 255u : value);
}

uint32_t qw_pixel_luma(uint32_t r, uint32_t g, uint32_t b) {
    return (77u * r + 150u * g + 29u * b + 128u) >> 8;
}

uint8_t qw_pixel_round_byte(double v) {
    /* NaN fails the first comparison and maps to 0. */
    if (!(v > 0.0)) {
        return 0u;
    }
    if (v >= 255.0) {
        return 255u;
    }
    return (uint8_t)(v + 0.5);
}

void qw_pixel_zero_padding(uint8_t *row, size_t active, size_t stride) {
    if (stride > active) {
        memset(row + active, 0, stride - active);
    }
}

size_t qw_pixel_effective_max_pixels(size_t requested) {
    return requested != 0u ? requested : QW_PIXEL_DEFAULT_MAX_PIXELS;
}

size_t qw_pixel_effective_max_bytes(size_t requested, size_t max_pixels) {
    if (requested != 0u) {
        return requested;
    }
    if (max_pixels > SIZE_MAX / 4u) {
        return SIZE_MAX;
    }
    return max_pixels * 4u;
}

int qw_pixel_matrix_finite(const QwPixelAffine *m) {
    if (m == NULL) {
        return 0;
    }
    /* Finite iff subtracting itself yields zero (NaN and +/-Inf fail). */
    return (m->m00 - m->m00) == 0.0 && (m->m01 - m->m01) == 0.0 &&
           (m->m02 - m->m02) == 0.0 && (m->m10 - m->m10) == 0.0 &&
           (m->m11 - m->m11) == 0.0 && (m->m12 - m->m12) == 0.0;
}

int qw_pixel_image_ok(const QwPixelImage *image) {
    uint32_t channels;
    size_t tight;
    if (image == NULL || image->pixels == NULL) {
        return 0;
    }
    if (image->width == 0u || image->height == 0u ||
        image->width > QW_PIXEL_MAX_DIMENSION ||
        image->height > QW_PIXEL_MAX_DIMENSION) {
        return 0;
    }
    channels = qw_pixel_channels(image->format);
    if (channels == 0u) {
        return 0;
    }
    if ((size_t)image->width > SIZE_MAX / (size_t)channels) {
        return 0;
    }
    tight = (size_t)image->width * (size_t)channels;
    if (image->stride < tight) {
        return 0;
    }
    if ((size_t)image->height > SIZE_MAX / image->stride) {
        return 0;
    }
    if (image->stride * (size_t)image->height != image->size) {
        return 0;
    }
    return 1;
}

int qwpixel_image_is_valid(const QwPixelImage *image) {
    return qw_pixel_image_ok(image);
}

int qw_pixel_overlap(const void *a, size_t a_size, const void *b,
                     size_t b_size) {
    uintptr_t ap;
    uintptr_t bp;
    if (a == NULL || b == NULL || a_size == 0u || b_size == 0u) {
        return 0;
    }
    ap = (uintptr_t)a;
    bp = (uintptr_t)b;
    if (ap <= bp) {
        return (size_t)(bp - ap) < a_size;
    }
    return (size_t)(ap - bp) < b_size;
}

void qw_pixel_convert_pixel(const uint8_t *src_px, QwPixelFormat src_format,
                            uint8_t *dst_px, QwPixelFormat dst_format) {
    uint32_t r;
    uint32_t g;
    uint32_t b;
    uint32_t a = 255u;
    if (src_format == dst_format) {
        /* Same-format conversion is a byte copy: premultiplied bytes, for
         * example, must round-trip exactly rather than through unpremultiply
         * and premultiply again. */
        memcpy(dst_px, src_px, (size_t)qw_pixel_channels(src_format));
        return;
    }
    if (src_format == QW_PIXEL_GRAY8) {
        r = g = b = src_px[0];
    } else {
        r = src_px[0];
        g = src_px[1];
        b = src_px[2];
        if (qw_pixel_has_alpha(src_format)) {
            a = src_px[3];
        }
    }
    if (src_format == QW_PIXEL_RGBA32_PREMUL) {
        r = qw_pixel_unpremul_byte(r, a);
        g = qw_pixel_unpremul_byte(g, a);
        b = qw_pixel_unpremul_byte(b, a);
    }
    switch (dst_format) {
    case QW_PIXEL_GRAY8:
        dst_px[0] = (uint8_t)qw_pixel_luma(r, g, b);
        break;
    case QW_PIXEL_RGB24:
        dst_px[0] = (uint8_t)r;
        dst_px[1] = (uint8_t)g;
        dst_px[2] = (uint8_t)b;
        break;
    case QW_PIXEL_RGBA32:
        dst_px[0] = (uint8_t)r;
        dst_px[1] = (uint8_t)g;
        dst_px[2] = (uint8_t)b;
        dst_px[3] = (uint8_t)a;
        break;
    case QW_PIXEL_RGBA32_PREMUL:
        dst_px[0] = qw_pixel_premul_byte(r, a);
        dst_px[1] = qw_pixel_premul_byte(g, a);
        dst_px[2] = qw_pixel_premul_byte(b, a);
        dst_px[3] = (uint8_t)a;
        break;
    default:
        /* qwpixel_convert validates formats before calling this helper. */
        break;
    }
}

/* ------------------------------------------------------------------------- */
/* Options                                                                   */
/* ------------------------------------------------------------------------- */

void qwpixel_options_init(QwPixelOptions *options) {
    if (options != NULL) {
        memset(options, 0, sizeof(*options));
        options->struct_size = sizeof(*options);
    }
}

void qwpixel_sample_options_init(QwPixelSampleOptions *options) {
    if (options != NULL) {
        memset(options, 0, sizeof(*options));
        options->struct_size = sizeof(*options);
        options->mode = QW_PIXEL_SAMPLE_AREA;
        options->edge = QW_PIXEL_EDGE_CLAMP;
    }
}

void qwpixel_composite_options_init(QwPixelCompositeOptions *options) {
    if (options != NULL) {
        memset(options, 0, sizeof(*options));
        options->struct_size = sizeof(*options);
        options->opacity = 255u;
    }
}

/* ------------------------------------------------------------------------- */
/* Allocation and ownership                                                  */
/* ------------------------------------------------------------------------- */

QwPixelStatus qwpixel_image_alloc_ex(QwPixelImage *out, uint32_t width,
                                     uint32_t height, QwPixelFormat format,
                                     size_t stride,
                                     const QwPixelOptions *options) {
    uint32_t channels;
    size_t tight;
    size_t size;
    size_t pixels;
    size_t max_pixels;
    size_t max_bytes;
    uint8_t *buffer;
    if (out == NULL) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    memset(out, 0, sizeof(*out));
    if (options != NULL && options->struct_size != 0u &&
        options->struct_size != sizeof(*options)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    channels = qw_pixel_channels(format);
    if (channels == 0u || width == 0u || height == 0u ||
        width > QW_PIXEL_MAX_DIMENSION || height > QW_PIXEL_MAX_DIMENSION) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    tight = (size_t)width * (size_t)channels;
    if (stride == 0u) {
        stride = tight;
    }
    if (stride < tight) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if ((size_t)height > SIZE_MAX / stride) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    size = stride * (size_t)height;
    pixels = (size_t)width * (size_t)height;
    max_pixels = qw_pixel_effective_max_pixels(
        options != NULL ? options->max_pixels : 0u);
    max_bytes = qw_pixel_effective_max_bytes(
        options != NULL ? options->max_bytes : 0u, max_pixels);
    if (pixels > max_pixels || size > max_bytes) {
        return QW_PIXEL_ERR_RESOURCE_LIMIT;
    }
    if (options != NULL && options->cancel != NULL &&
        options->cancel(options->cancel_context) != 0) {
        return QW_PIXEL_ERR_CANCELLED;
    }
    buffer = (uint8_t *)calloc(1, size);
    if (buffer == NULL) {
        return QW_PIXEL_ERR_OUT_OF_MEMORY;
    }
    if (options != NULL && options->cancel != NULL &&
        options->cancel(options->cancel_context) != 0) {
        free(buffer);
        return QW_PIXEL_ERR_CANCELLED;
    }
    out->pixels = buffer;
    out->size = size;
    out->stride = stride;
    out->width = width;
    out->height = height;
    out->format = format;
    return QW_PIXEL_OK;
}

QwPixelStatus qwpixel_image_alloc(QwPixelImage *out, uint32_t width,
                                  uint32_t height, QwPixelFormat format,
                                  size_t stride) {
    return qwpixel_image_alloc_ex(out, width, height, format, stride, NULL);
}

void qwpixel_image_release(QwPixelImage *image) {
    if (image != NULL) {
        free(image->pixels);
        memset(image, 0, sizeof(*image));
    }
}

/* ------------------------------------------------------------------------- */
/* Format conversion                                                         */
/* ------------------------------------------------------------------------- */

QwPixelStatus qwpixel_convert(const QwPixelImage *src, QwPixelImage *dst) {
    uint32_t channels;
    size_t active;
    size_t x;
    size_t y;
    if (!qw_pixel_image_ok(src) || !qw_pixel_image_ok(dst)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (src->width != dst->width || src->height != dst->height) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (qw_pixel_has_alpha(src->format) && !qw_pixel_has_alpha(dst->format)) {
        /* Dropping an alpha channel is only lossless when every pixel is
         * fully opaque; otherwise the caller must composite explicitly. */
        size_t src_channels = (size_t)qw_pixel_channels(src->format);
        for (y = 0; y < (size_t)src->height; ++y) {
            const uint8_t *row = src->pixels + y * src->stride;
            for (x = 0; x < (size_t)src->width; ++x) {
                if (row[x * src_channels + 3u] != 255u) {
                    return QW_PIXEL_ERR_UNSUPPORTED;
                }
            }
        }
    }
    if (qw_pixel_overlap(src->pixels, src->size, dst->pixels, dst->size)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    channels = qw_pixel_channels(dst->format);
    active = (size_t)dst->width * (size_t)channels;
    for (y = 0; y < (size_t)dst->height; ++y) {
        const uint8_t *src_row =
            src->pixels + y * src->stride;
        uint8_t *dst_row = dst->pixels + y * dst->stride;
        for (x = 0; x < (size_t)dst->width; ++x) {
            qw_pixel_convert_pixel(
                src_row + x * qw_pixel_channels(src->format),
                src->format, dst_row + x * (size_t)channels, dst->format);
        }
        qw_pixel_zero_padding(dst_row, active, dst->stride);
    }
    return QW_PIXEL_OK;
}

/* ------------------------------------------------------------------------- */
/* Premultiply / unpremultiply                                               */
/* ------------------------------------------------------------------------- */

static QwPixelStatus premul_common(const QwPixelImage *src, QwPixelImage *dst,
                                   int forward) {
    size_t x;
    size_t y;
    if (!qw_pixel_image_ok(src) || !qw_pixel_image_ok(dst)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (src->width != dst->width || src->height != dst->height) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (forward) {
        if (src->format != QW_PIXEL_RGBA32 ||
            dst->format != QW_PIXEL_RGBA32_PREMUL) {
            return QW_PIXEL_ERR_UNSUPPORTED;
        }
    } else if (src->format != QW_PIXEL_RGBA32_PREMUL ||
               dst->format != QW_PIXEL_RGBA32) {
        return QW_PIXEL_ERR_UNSUPPORTED;
    }
    if (qw_pixel_overlap(src->pixels, src->size, dst->pixels, dst->size)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    for (y = 0; y < (size_t)dst->height; ++y) {
        const uint8_t *src_row = src->pixels + y * src->stride;
        uint8_t *dst_row = dst->pixels + y * dst->stride;
        for (x = 0; x < (size_t)dst->width; ++x) {
            const uint8_t *sp = src_row + x * 4u;
            uint8_t *dp = dst_row + x * 4u;
            uint32_t a = sp[3];
            if (forward) {
                dp[0] = qw_pixel_premul_byte(sp[0], a);
                dp[1] = qw_pixel_premul_byte(sp[1], a);
                dp[2] = qw_pixel_premul_byte(sp[2], a);
            } else {
                dp[0] = qw_pixel_unpremul_byte(sp[0], a);
                dp[1] = qw_pixel_unpremul_byte(sp[1], a);
                dp[2] = qw_pixel_unpremul_byte(sp[2], a);
            }
            dp[3] = (uint8_t)a;
        }
        qw_pixel_zero_padding(dst_row, (size_t)dst->width * 4u, dst->stride);
    }
    return QW_PIXEL_OK;
}

QwPixelStatus qwpixel_premultiply(const QwPixelImage *src, QwPixelImage *dst) {
    return premul_common(src, dst, 1);
}

QwPixelStatus qwpixel_unpremultiply(const QwPixelImage *src,
                                    QwPixelImage *dst) {
    return premul_common(src, dst, 0);
}

/* ------------------------------------------------------------------------- */
/* Planar pack / unpack                                                      */
/* ------------------------------------------------------------------------- */

static int planes_overlap_each_other(const QwPixelPlane *planes,
                                     size_t plane_count) {
    size_t i;
    size_t j;
    for (i = 0; i < plane_count; ++i) {
        for (j = i + 1u; j < plane_count; ++j) {
            if (qw_pixel_overlap(planes[i].data, planes[i].size,
                                 planes[j].data, planes[j].size)) {
                return 1;
            }
        }
    }
    return 0;
}

QwPixelStatus qwpixel_unpack(const QwPixelImage *src, QwPixelPlane *planes,
                             size_t plane_count) {
    uint32_t channels;
    uint32_t c;
    size_t x;
    size_t y;
    if (!qw_pixel_image_ok(src) || planes == NULL) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    channels = qw_pixel_channels(src->format);
    if (plane_count != (size_t)channels) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    for (c = 0; c < channels; ++c) {
        if (planes[c].data == NULL || planes[c].stride < (size_t)src->width) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if ((size_t)src->height > SIZE_MAX / planes[c].stride) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if (planes[c].size != planes[c].stride * (size_t)src->height) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
    }
    if (planes_overlap_each_other(planes, plane_count)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    for (c = 0; c < channels; ++c) {
        if (qw_pixel_overlap(src->pixels, src->size, planes[c].data,
                             planes[c].size)) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
    }
    for (y = 0; y < (size_t)src->height; ++y) {
        const uint8_t *src_row = src->pixels + y * src->stride;
        for (c = 0; c < channels; ++c) {
            uint8_t *plane_row = planes[c].data + y * planes[c].stride;
            for (x = 0; x < (size_t)src->width; ++x) {
                plane_row[x] = src_row[x * (size_t)channels + c];
            }
            qw_pixel_zero_padding(plane_row, (size_t)src->width,
                                  planes[c].stride);
        }
    }
    return QW_PIXEL_OK;
}

QwPixelStatus qwpixel_pack(const QwPixelPlane *planes, size_t plane_count,
                           QwPixelImage *dst) {
    uint32_t channels;
    uint32_t c;
    size_t x;
    size_t y;
    size_t active;
    if (!qw_pixel_image_ok(dst) || planes == NULL) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    channels = qw_pixel_channels(dst->format);
    if (plane_count != (size_t)channels) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    for (c = 0; c < channels; ++c) {
        if (planes[c].data == NULL || planes[c].stride < (size_t)dst->width) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if ((size_t)dst->height > SIZE_MAX / planes[c].stride) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
        if (planes[c].size != planes[c].stride * (size_t)dst->height) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
    }
    if (planes_overlap_each_other(planes, plane_count)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    for (c = 0; c < channels; ++c) {
        if (qw_pixel_overlap(dst->pixels, dst->size, planes[c].data,
                             planes[c].size)) {
            return QW_PIXEL_ERR_INVALID_ARGUMENT;
        }
    }
    active = (size_t)dst->width * (size_t)channels;
    for (y = 0; y < (size_t)dst->height; ++y) {
        uint8_t *dst_row = dst->pixels + y * dst->stride;
        for (x = 0; x < (size_t)dst->width; ++x) {
            for (c = 0; c < channels; ++c) {
                dst_row[x * (size_t)channels + c] =
                    planes[c].data[y * planes[c].stride + x];
            }
        }
        qw_pixel_zero_padding(dst_row, active, dst->stride);
    }
    return QW_PIXEL_OK;
}

/* ------------------------------------------------------------------------- */
/* Crop                                                                      */
/* ------------------------------------------------------------------------- */

QwPixelStatus qwpixel_crop(const QwPixelImage *src, QwPixelImage *dst,
                           int32_t x, int32_t y, uint32_t width,
                           uint32_t height) {
    uint32_t channels;
    size_t active;
    size_t row;
    if (!qw_pixel_image_ok(src) || !qw_pixel_image_ok(dst)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (dst->format != src->format || dst->width != width ||
        dst->height != height || width == 0u || height == 0u) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (x < 0 || y < 0) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if ((int64_t)x + (int64_t)width > (int64_t)src->width ||
        (int64_t)y + (int64_t)height > (int64_t)src->height) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    if (qw_pixel_overlap(src->pixels, src->size, dst->pixels, dst->size)) {
        return QW_PIXEL_ERR_INVALID_ARGUMENT;
    }
    channels = qw_pixel_channels(src->format);
    active = (size_t)width * (size_t)channels;
    for (row = 0; row < (size_t)height; ++row) {
        const uint8_t *src_row = src->pixels +
                                 ((size_t)y + row) * src->stride +
                                 (size_t)x * (size_t)channels;
        uint8_t *dst_row = dst->pixels + row * dst->stride;
        memcpy(dst_row, src_row, active);
        qw_pixel_zero_padding(dst_row, active, dst->stride);
    }
    return QW_PIXEL_OK;
}
