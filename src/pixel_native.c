/* quirewise-pixel: append-only native sample view and RGBA8 preview (A1-D1).
 *
 * Pure C11; no dependency beyond the C standard library.  No libm: float
 * linear-light preview sRGB encoding uses an exact precomputed threshold table
 * (pixel_native_srgb_table.h).  The existing 8-bit pixel.h ABI is untouched. */

#include "quirewise/pixel/native.h"

#include "pixel_native_srgb_table.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define QW_NATIVE_NO_INDEX UINT32_MAX

static uint32_t qw_native_mask_for_bits(uint32_t bits) {
    return bits >= 32u ? 0xFFFFFFFFu : ((1u << bits) - 1u);
}

static uint32_t qw_native_max_for_bits(uint32_t bits) {
    return qw_native_mask_for_bits(bits);
}

static void qw_native_diag_reset(QwPixelNativeDiagnostic *diag) {
    if (diag != NULL) {
        memset(diag, 0, sizeof(*diag));
        diag->struct_size = sizeof(*diag);
        diag->reason = QW_PIXEL_NATIVE_DIAG_NONE;
        diag->plane = QW_NATIVE_NO_INDEX;
        diag->channel = QW_NATIVE_NO_INDEX;
        diag->detail = "";
    }
}

static QwPixelStatus qw_native_fail(QwPixelNativeDiagnostic *diag,
                                    QwPixelStatus status,
                                    QwPixelNativeDiagnosticReason reason,
                                    uint32_t plane, uint32_t channel,
                                    uint64_t offset, uint64_t value,
                                    uint64_t limit, const char *detail) {
    if (diag != NULL) {
        diag->struct_size = sizeof(*diag);
        diag->reason = reason;
        diag->plane = plane;
        diag->channel = channel;
        diag->reserved = 0u;
        diag->offset = offset;
        diag->value = value;
        diag->limit = limit;
        diag->detail = detail != NULL ? detail : "";
    }
    return status;
}

static int qw_native_mul_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (a != 0u && b > UINT64_MAX / a) {
        return 0;
    }
    *out = a * b;
    return 1;
}

static int qw_native_add_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) {
        return 0;
    }
    *out = a + b;
    return 1;
}

static uint32_t qw_native_read_container(const uint8_t *p,
                                         uint32_t container_bits, int big) {
    if (container_bits == 8u) {
        return (uint32_t)p[0];
    }
    if (container_bits == 16u) {
        if (big) {
            return ((uint32_t)p[0] << 8) | (uint32_t)p[1];
        }
        return ((uint32_t)p[1] << 8) | (uint32_t)p[0];
    }
    if (big) {
        return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
               ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    }
    return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[1] << 8) | (uint32_t)p[0];
}

static float qw_native_bits_to_float(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static float qw_native_half_to_float(uint16_t h) {
    uint32_t sign = ((uint32_t)h & 0x8000u) << 16;
    int exp = (int)(((uint32_t)h >> 10) & 0x1Fu);
    uint32_t mant = (uint32_t)h & 0x3FFu;
    uint32_t bits;
    if (exp == 0) {
        if (mant == 0u) {
            bits = sign;
        } else {
            exp = 1;
            while ((mant & 0x400u) == 0u) {
                mant <<= 1;
                exp--;
            }
            mant &= 0x3FFu;
            bits = sign | ((uint32_t)(exp + 127 - 15) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((uint32_t)(exp + 127 - 15) << 23) | (mant << 13);
    }
    return qw_native_bits_to_float(bits);
}

static size_t qw_native_sample_offset(const QwPixelNativeBuffer *b,
                                      uint32_t x, uint32_t y, uint32_t channel,
                                      uint32_t sample_bytes) {
    uint32_t plane_index = b->plane_count == 1u ? 0u : channel;
    uint32_t within = b->plane_count == 1u ? channel : 0u;
    const QwPixelNativePlane *plane = &b->planes[plane_index];
    uint64_t off = plane->offset + (uint64_t)y * plane->stride +
                   ((uint64_t)x * (uint64_t)plane->channels + (uint64_t)within) *
                       (uint64_t)sample_bytes;
    return (size_t)off;
}

static uint32_t qw_native_read_uint(const QwPixelNativeBuffer *b, uint32_t x,
                                    uint32_t y, uint32_t channel,
                                    uint32_t sample_bytes, uint32_t maxv) {
    size_t off = qw_native_sample_offset(b, x, y, channel, sample_bytes);
    uint32_t raw = qw_native_read_container(
        b->data + off, b->container_bits, b->endian == QW_PIXEL_ENDIAN_BIG);
    if (b->valid_bits == b->container_bits) {
        return raw;
    }
    if (b->bit_alignment == QW_PIXEL_BIT_ALIGNMENT_MSB) {
        return raw >> (b->container_bits - b->valid_bits);
    }
    return raw & maxv;
}

static double qw_native_read_float(const QwPixelNativeBuffer *b, uint32_t x,
                                   uint32_t y, uint32_t channel,
                                   uint32_t sample_bytes) {
    size_t off = qw_native_sample_offset(b, x, y, channel, sample_bytes);
    uint32_t bits = qw_native_read_container(
        b->data + off, b->container_bits, b->endian == QW_PIXEL_ENDIAN_BIG);
    if (b->sample_kind == QW_PIXEL_SAMPLE_FLOAT16) {
        return (double)qw_native_half_to_float((uint16_t)(bits & 0xFFFFu));
    }
    return (double)qw_native_bits_to_float(bits);
}

static uint8_t qw_native_scale_u8(uint32_t value, uint32_t maxv) {
    uint64_t scaled = ((uint64_t)value * 255u + (uint64_t)(maxv / 2u)) /
                      (uint64_t)maxv;
    return (uint8_t)scaled;
}

static uint32_t qw_native_unpremul_u32(uint32_t p, uint32_t a, uint32_t maxv) {
    uint64_t value;
    if (a == 0u) {
        return 0u;
    }
    value = ((uint64_t)p * (uint64_t)maxv + (uint64_t)(a / 2u)) / (uint64_t)a;
    if (value > (uint64_t)maxv) {
        value = (uint64_t)maxv;
    }
    return (uint32_t)value;
}

static double qw_native_clamp01(double value) {
    if (value < 0.0) {
        return 0.0;
    }
    if (value > 1.0) {
        return 1.0;
    }
    return value;
}

static uint8_t qw_native_round_clamped(double value) {
    if (!(value > 0.0)) {
        return 0u;
    }
    if (value >= 255.0) {
        return 255u;
    }
    return (uint8_t)(unsigned int)(value + 0.5);
}

static uint8_t qw_native_srgb_byte(double value) {
    uint32_t lo = 0u;
    uint32_t hi = 255u;
    if (!(value > 0.0)) {
        return 0u;
    }
    if (value >= 1.0) {
        return 255u;
    }
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        if (value < qw_pixel_srgb_thresholds[mid]) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return (uint8_t)lo;
}

static uint8_t qw_native_linear_u8(double value) {
    double scaled = qw_native_clamp01(value) * 255.0 + 0.5;
    return (uint8_t)(unsigned int)scaled;
}

/* ------------------------------------------------------------------------- */
/* Initialization and diagnostic names                                       */
/* ------------------------------------------------------------------------- */

void qwpixel_native_buffer_init(QwPixelNativeBuffer *buffer) {
    if (buffer != NULL) {
        memset(buffer, 0, sizeof(*buffer));
        buffer->struct_size = sizeof(*buffer);
    }
}

void qwpixel_native_preview_options_init(QwPixelNativePreviewOptions *options) {
    if (options != NULL) {
        memset(options, 0, sizeof(*options));
        options->struct_size = sizeof(*options);
    }
}

void qwpixel_native_diagnostic_init(QwPixelNativeDiagnostic *diagnostic) {
    if (diagnostic != NULL) {
        qw_native_diag_reset(diagnostic);
    }
}

void qwpixel_native_preview_report_init(QwPixelNativePreviewReport *report) {
    if (report != NULL) {
        memset(report, 0, sizeof(*report));
        report->struct_size = sizeof(*report);
    }
}

const char *qwpixel_native_diagnostic_reason_name(
    QwPixelNativeDiagnosticReason reason) {
    switch (reason) {
    case QW_PIXEL_NATIVE_DIAG_NONE: return "NONE";
    case QW_PIXEL_NATIVE_DIAG_NULL_ARGUMENT: return "NULL_ARGUMENT";
    case QW_PIXEL_NATIVE_DIAG_STRUCT_SIZE: return "STRUCT_SIZE";
    case QW_PIXEL_NATIVE_DIAG_FLAGS: return "FLAGS";
    case QW_PIXEL_NATIVE_DIAG_OWNERSHIP: return "OWNERSHIP";
    case QW_PIXEL_NATIVE_DIAG_DATA: return "DATA";
    case QW_PIXEL_NATIVE_DIAG_BYTE_SIZE: return "BYTE_SIZE";
    case QW_PIXEL_NATIVE_DIAG_DIMENSION: return "DIMENSION";
    case QW_PIXEL_NATIVE_DIAG_CHANNEL_COUNT: return "CHANNEL_COUNT";
    case QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE: return "CHANNEL_ROLE";
    case QW_PIXEL_NATIVE_DIAG_SAMPLE_KIND: return "SAMPLE_KIND";
    case QW_PIXEL_NATIVE_DIAG_CONTAINER_BITS: return "CONTAINER_BITS";
    case QW_PIXEL_NATIVE_DIAG_VALID_BITS: return "VALID_BITS";
    case QW_PIXEL_NATIVE_DIAG_BIT_ALIGNMENT: return "BIT_ALIGNMENT";
    case QW_PIXEL_NATIVE_DIAG_ENDIAN: return "ENDIAN";
    case QW_PIXEL_NATIVE_DIAG_ALIGNMENT: return "ALIGNMENT";
    case QW_PIXEL_NATIVE_DIAG_COLOR_SPACE: return "COLOR_SPACE";
    case QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT: return "CHANNEL_LAYOUT";
    case QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION: return "ALPHA_ASSOCIATION";
    case QW_PIXEL_NATIVE_DIAG_PLANE_COUNT: return "PLANE_COUNT";
    case QW_PIXEL_NATIVE_DIAG_PLANE_LAYOUT: return "PLANE_LAYOUT";
    case QW_PIXEL_NATIVE_DIAG_STRIDE: return "STRIDE";
    case QW_PIXEL_NATIVE_DIAG_OFFSET: return "OFFSET";
    case QW_PIXEL_NATIVE_DIAG_OVERFLOW: return "OVERFLOW";
    case QW_PIXEL_NATIVE_DIAG_OVERLAP: return "OVERLAP";
    case QW_PIXEL_NATIVE_DIAG_ICC_PROFILE: return "ICC_PROFILE";
    case QW_PIXEL_NATIVE_DIAG_POLICY: return "POLICY";
    case QW_PIXEL_NATIVE_DIAG_BUDGET: return "BUDGET";
    case QW_PIXEL_NATIVE_DIAG_NONFINITE: return "NONFINITE";
    case QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED: return "LOSS_NOT_ALLOWED";
    case QW_PIXEL_NATIVE_DIAG_LOSS_ALLOWANCE: return "LOSS_ALLOWANCE";
    case QW_PIXEL_NATIVE_DIAG_CANCELLED: return "CANCELLED";
    case QW_PIXEL_NATIVE_DIAG_OUTPUT: return "OUTPUT";
    case QW_PIXEL_NATIVE_DIAG_INTERNAL: return "INTERNAL";
    default: return "UNKNOWN";
    }
}

/* ------------------------------------------------------------------------- */
/* Validation                                                                 */
/* ------------------------------------------------------------------------- */

QwPixelStatus qwpixel_native_validate(
    const QwPixelNativeBuffer *buffer,
    QwPixelNativeDiagnostic *out_diagnostic) {
    uint32_t sample_bytes;
    uint32_t align;
    uint64_t ends[QW_PIXEL_NATIVE_MAX_PLANES];
    uint32_t p;
    uint32_t c;

    qw_native_diag_reset(out_diagnostic);
    if (buffer == NULL) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_NULL_ARGUMENT,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u, 0u,
                              0u, "native buffer is NULL");
    }
    if (buffer->struct_size != 0u && buffer->struct_size != sizeof(*buffer)) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_STRUCT_SIZE,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->struct_size,
                              (uint64_t)sizeof(*buffer),
                              "native buffer struct_size mismatch");
    }
    if (buffer->flags != 0u) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_FLAGS,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->flags, 0u,
                              "native buffer flags must be 0");
    }
    for (c = 0u; c < 4u; ++c) {
        if (buffer->reserved[c] != 0u) {
            return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_FLAGS,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  buffer->reserved[c], 0u,
                                  "native buffer reserved fields must be 0");
        }
    }
    if (buffer->ownership != QW_PIXEL_NATIVE_OWNERSHIP_BORROWED) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_OWNERSHIP,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->ownership,
                              (uint64_t)QW_PIXEL_NATIVE_OWNERSHIP_BORROWED,
                              "native views must be borrowed read-only");
    }
    if (buffer->data == NULL) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_DATA, QW_NATIVE_NO_INDEX,
                              QW_NATIVE_NO_INDEX, 0u, 0u, 0u,
                              "native data pointer is NULL");
    }
    if (buffer->byte_size == 0u) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_BYTE_SIZE,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u, 0u,
                              0u, "native byte_size must be non-zero");
    }
    if (buffer->width == 0u || buffer->height == 0u) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_DIMENSION,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              buffer->width == 0u ? (uint64_t)buffer->width
                                                  : (uint64_t)buffer->height,
                              (uint64_t)QW_PIXEL_NATIVE_MAX_DIMENSION,
                              "native width/height must be positive");
    }
    if (buffer->width > QW_PIXEL_NATIVE_MAX_DIMENSION ||
        buffer->height > QW_PIXEL_NATIVE_MAX_DIMENSION) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_RESOURCE_LIMIT,
                              QW_PIXEL_NATIVE_DIAG_DIMENSION,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              buffer->width > QW_PIXEL_NATIVE_MAX_DIMENSION
                                  ? (uint64_t)buffer->width
                                  : (uint64_t)buffer->height,
                              (uint64_t)QW_PIXEL_NATIVE_MAX_DIMENSION,
                              "native dimension exceeds the per-side limit");
    }
    if (buffer->channel_count < 1u ||
        buffer->channel_count > QW_PIXEL_NATIVE_MAX_CHANNELS) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_CHANNEL_COUNT,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->channel_count,
                              (uint64_t)QW_PIXEL_NATIVE_MAX_CHANNELS,
                              "native channel_count out of range");
    }
    switch (buffer->sample_kind) {
    case QW_PIXEL_SAMPLE_UINT:
        if (buffer->container_bits != 8u && buffer->container_bits != 16u &&
            buffer->container_bits != 32u) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_CONTAINER_BITS,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->container_bits, 32u,
                                  "integer container_bits must be 8, 16 or 32");
        }
        if (!(buffer->valid_bits == 8u || buffer->valid_bits == 10u ||
              buffer->valid_bits == 12u || buffer->valid_bits == 16u ||
              buffer->valid_bits == 32u) ||
            buffer->valid_bits > buffer->container_bits) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_VALID_BITS,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->valid_bits,
                                  (uint64_t)buffer->container_bits,
                                  "valid_bits must be 8/10/12/16/32 and fit the container");
        }
        if (buffer->bit_alignment != QW_PIXEL_BIT_ALIGNMENT_DEFAULT &&
            buffer->bit_alignment != QW_PIXEL_BIT_ALIGNMENT_LSB &&
            buffer->bit_alignment != QW_PIXEL_BIT_ALIGNMENT_MSB) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_BIT_ALIGNMENT,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->bit_alignment, 2u,
                                  "unknown bit alignment");
        }
        break;
    case QW_PIXEL_SAMPLE_FLOAT16:
    case QW_PIXEL_SAMPLE_FLOAT32: {
        uint32_t expected =
            buffer->sample_kind == QW_PIXEL_SAMPLE_FLOAT16 ? 16u : 32u;
        if (buffer->container_bits != expected) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_CONTAINER_BITS,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->container_bits,
                                  (uint64_t)expected,
                                  "float container_bits does not match its kind");
        }
        if (buffer->valid_bits != expected) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_VALID_BITS,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->valid_bits,
                                  (uint64_t)expected,
                                  "float valid_bits must equal container_bits");
        }
        if (buffer->bit_alignment != QW_PIXEL_BIT_ALIGNMENT_DEFAULT &&
            buffer->bit_alignment != QW_PIXEL_BIT_ALIGNMENT_LSB &&
            buffer->bit_alignment != QW_PIXEL_BIT_ALIGNMENT_MSB) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_BIT_ALIGNMENT,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->bit_alignment, 2u,
                                  "unknown bit alignment");
        }
        break;
    }
    default:
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_SAMPLE_KIND,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->sample_kind,
                              (uint64_t)QW_PIXEL_SAMPLE_FLOAT32,
                              "unknown native sample kind");
    }
    sample_bytes = buffer->container_bits / 8u;
    if (sample_bytes == 1u) {
        if (buffer->endian != QW_PIXEL_ENDIAN_NONE) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_ENDIAN,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->endian,
                                  (uint64_t)QW_PIXEL_ENDIAN_NONE,
                                  "single-byte containers must use ENDIAN_NONE");
        }
    } else if (buffer->endian != QW_PIXEL_ENDIAN_LITTLE &&
               buffer->endian != QW_PIXEL_ENDIAN_BIG) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_ENDIAN,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->endian,
                              (uint64_t)QW_PIXEL_ENDIAN_BIG,
                              "multi-byte containers need LITTLE or BIG endian");
    }
    for (c = 0u; c < buffer->channel_count; ++c) {
        uint32_t role = (uint32_t)buffer->channel_roles[c];
        if (role < (uint32_t)QW_PIXEL_CHANNEL_GRAY ||
            role > (uint32_t)QW_PIXEL_CHANNEL_EXTRA) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE,
                                  QW_NATIVE_NO_INDEX, c, 0u, (uint64_t)role,
                                  (uint64_t)QW_PIXEL_CHANNEL_EXTRA,
                                  "unknown channel role");
        }
    }
    if (buffer->alpha_association != QW_PIXEL_ALPHA_NONE &&
        buffer->alpha_association != QW_PIXEL_ALPHA_STRAIGHT &&
        buffer->alpha_association != QW_PIXEL_ALPHA_PREMULTIPLIED) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->alpha_association,
                              (uint64_t)QW_PIXEL_ALPHA_PREMULTIPLIED,
                              "unknown alpha association");
    }
    switch (buffer->color_space) {
    case QW_PIXEL_COLOR_SPACE_GRAY: {
        int alpha = 0;
        if (buffer->channel_count != 1u && buffer->channel_count != 2u) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_UNSUPPORTED,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->channel_count, 2u,
                                  "GRAY supports only [GRAY] or [GRAY, ALPHA]");
        }
        if (buffer->channel_roles[0] != QW_PIXEL_CHANNEL_GRAY) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE,
                                  QW_NATIVE_NO_INDEX, 0u, 0u,
                                  (uint64_t)buffer->channel_roles[0],
                                  (uint64_t)QW_PIXEL_CHANNEL_GRAY,
                                  "GRAY channel 0 must be GRAY");
        }
        if (buffer->channel_count == 2u) {
            if (buffer->channel_roles[1] != QW_PIXEL_CHANNEL_ALPHA) {
                return qw_native_fail(out_diagnostic,
                                      QW_PIXEL_ERR_INVALID_ARGUMENT,
                                      QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE,
                                      QW_NATIVE_NO_INDEX, 1u, 0u,
                                      (uint64_t)buffer->channel_roles[1],
                                      (uint64_t)QW_PIXEL_CHANNEL_ALPHA,
                                      "GRAY channel 1 must be ALPHA");
            }
            alpha = 1;
        }
        if ((alpha != 0 &&
             buffer->alpha_association == QW_PIXEL_ALPHA_NONE) ||
            (alpha == 0 &&
             buffer->alpha_association != QW_PIXEL_ALPHA_NONE)) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->alpha_association,
                                  (uint64_t)QW_PIXEL_ALPHA_STRAIGHT,
                                  "alpha association does not match the GRAY layout");
        }
        break;
    }
    case QW_PIXEL_COLOR_SPACE_RGB: {
        int alpha = 0;
        if (buffer->channel_count < 3u) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_UNSUPPORTED,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->channel_count, 3u,
                                  "RGB needs at least [R,G,B]");
        }
        if (buffer->channel_roles[0] != QW_PIXEL_CHANNEL_RED ||
            buffer->channel_roles[1] != QW_PIXEL_CHANNEL_GREEN ||
            buffer->channel_roles[2] != QW_PIXEL_CHANNEL_BLUE) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  0u, 0u,
                                  "RGB channels 0..2 must be R,G,B");
        }
        for (c = 3u; c < buffer->channel_count; ++c) {
            if (c == 3u && buffer->channel_roles[c] == QW_PIXEL_CHANNEL_ALPHA) {
                alpha = 1;
                continue;
            }
            if (buffer->channel_roles[c] != QW_PIXEL_CHANNEL_EXTRA) {
                return qw_native_fail(out_diagnostic,
                                      QW_PIXEL_ERR_INVALID_ARGUMENT,
                                      QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE,
                                      QW_NATIVE_NO_INDEX, c, 0u,
                                      (uint64_t)buffer->channel_roles[c],
                                      (uint64_t)QW_PIXEL_CHANNEL_EXTRA,
                                      "RGB channels after B must be optional ALPHA then EXTRA");
            }
        }
        if ((alpha != 0 &&
             buffer->alpha_association == QW_PIXEL_ALPHA_NONE) ||
            (alpha == 0 &&
             buffer->alpha_association != QW_PIXEL_ALPHA_NONE)) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->alpha_association,
                                  (uint64_t)QW_PIXEL_ALPHA_STRAIGHT,
                                  "alpha association does not match the RGB layout");
        }
        break;
    }
    case QW_PIXEL_COLOR_SPACE_CMYK:
        if (buffer->channel_count != 4u ||
            buffer->channel_roles[0] != QW_PIXEL_CHANNEL_CYAN ||
            buffer->channel_roles[1] != QW_PIXEL_CHANNEL_MAGENTA ||
            buffer->channel_roles[2] != QW_PIXEL_CHANNEL_YELLOW ||
            buffer->channel_roles[3] != QW_PIXEL_CHANNEL_KEY) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_UNSUPPORTED,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->channel_count, 4u,
                                  "CMYK must be exactly [C,M,Y,K]");
        }
        if (buffer->alpha_association != QW_PIXEL_ALPHA_NONE) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->alpha_association,
                                  (uint64_t)QW_PIXEL_ALPHA_NONE,
                                  "CMYK has no alpha channel");
        }
        break;
    case QW_PIXEL_COLOR_SPACE_YCBCR:
        if (buffer->channel_count != 3u ||
            buffer->channel_roles[0] != QW_PIXEL_CHANNEL_LUMA ||
            buffer->channel_roles[1] != QW_PIXEL_CHANNEL_CB ||
            buffer->channel_roles[2] != QW_PIXEL_CHANNEL_CR) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_UNSUPPORTED,
                                  QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->channel_count, 3u,
                                  "YCbCr must be exactly [LUMA, CB, CR]");
        }
        if (buffer->alpha_association != QW_PIXEL_ALPHA_NONE) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)buffer->alpha_association,
                                  (uint64_t)QW_PIXEL_ALPHA_NONE,
                                  "YCbCr has no alpha channel");
        }
        break;
    default:
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_COLOR_SPACE,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->color_space,
                              (uint64_t)QW_PIXEL_COLOR_SPACE_YCBCR,
                              "unknown color space");
    }
    if ((buffer->icc_profile == NULL) != (buffer->icc_profile_size == 0u)) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_ICC_PROFILE,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->icc_profile_size, 0u,
                              "icc_profile and icc_profile_size must both be set or both be absent");
    }
    if (buffer->plane_count < 1u ||
        buffer->plane_count > QW_PIXEL_NATIVE_MAX_PLANES) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_PLANE_COUNT,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->plane_count,
                              (uint64_t)QW_PIXEL_NATIVE_MAX_PLANES,
                              "plane_count out of range");
    }
    if (buffer->plane_count != 1u &&
        buffer->plane_count != buffer->channel_count) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
                              QW_PIXEL_NATIVE_DIAG_PLANE_COUNT,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)buffer->plane_count,
                              (uint64_t)buffer->channel_count,
                              "plane_count must be 1 (interleaved) or channel_count (planar)");
    }
    align = buffer->alignment_bytes == 0u ? 1u : buffer->alignment_bytes;
    if ((align & (align - 1u)) != 0u) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_ALIGNMENT,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)align, 0u,
                              "alignment_bytes must be 0 or a power of two");
    }
    if (((uintptr_t)buffer->data % (uintptr_t)align) != 0u) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_ALIGNMENT,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)((uintptr_t)buffer->data %
                                         (uintptr_t)align),
                              (uint64_t)align,
                              "data pointer does not meet alignment_bytes");
    }
    for (p = 0u; p < buffer->plane_count; ++p) {
        const QwPixelNativePlane *plane = &buffer->planes[p];
        uint32_t expected_channels = buffer->plane_count == 1u
                                         ? buffer->channel_count
                                         : 1u;
        uint64_t row_bytes;
        uint64_t extent;
        uint64_t end;
        if (plane->height != buffer->height) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_PLANE_LAYOUT,
                                  p, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)plane->height,
                                  (uint64_t)buffer->height,
                                  "plane height must equal the buffer height");
        }
        if (plane->channels != expected_channels) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_PLANE_LAYOUT,
                                  p, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)plane->channels,
                                  (uint64_t)expected_channels,
                                  "plane channels do not match the layout");
        }
        if (plane->offset % (uint64_t)align != 0u ||
            plane->stride % (uint64_t)align != 0u) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_ALIGNMENT,
                                  p, QW_NATIVE_NO_INDEX, plane->offset,
                                  plane->stride, (uint64_t)align,
                                  "plane offset/stride does not meet alignment_bytes");
        }
        if (!qw_native_mul_u64((uint64_t)buffer->width,
                               (uint64_t)plane->channels, &row_bytes) ||
            !qw_native_mul_u64(row_bytes, (uint64_t)sample_bytes,
                               &row_bytes)) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_RESOURCE_LIMIT,
                                  QW_PIXEL_NATIVE_DIAG_OVERFLOW, p,
                                  QW_NATIVE_NO_INDEX, plane->offset, 0u, 0u,
                                  "plane row byte arithmetic overflow");
        }
        if (plane->stride < row_bytes) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_STRIDE, p,
                                  QW_NATIVE_NO_INDEX, plane->offset,
                                  plane->stride, row_bytes,
                                  "plane stride is smaller than its row bytes");
        }
        if (!qw_native_mul_u64((uint64_t)(buffer->height - 1u),
                               plane->stride, &extent) ||
            !qw_native_add_u64(plane->offset, extent, &end) ||
            !qw_native_add_u64(end, row_bytes, &end)) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_RESOURCE_LIMIT,
                                  QW_PIXEL_NATIVE_DIAG_OVERFLOW, p,
                                  QW_NATIVE_NO_INDEX, plane->offset,
                                  plane->stride, 0u,
                                  "plane extent arithmetic overflow");
        }
        if (end > (uint64_t)buffer->byte_size) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_BYTE_SIZE, p,
                                  QW_NATIVE_NO_INDEX, end, end,
                                  (uint64_t)buffer->byte_size,
                                  "plane extent exceeds byte_size");
        }
        ends[p] = end;
    }
    for (p = 0u; p < buffer->plane_count; ++p) {
        for (c = p + 1u; c < buffer->plane_count; ++c) {
            if (buffer->planes[p].offset < ends[c] &&
                buffer->planes[c].offset < ends[p]) {
                return qw_native_fail(out_diagnostic,
                                      QW_PIXEL_ERR_INVALID_ARGUMENT,
                                      QW_PIXEL_NATIVE_DIAG_OVERLAP, c,
                                      QW_NATIVE_NO_INDEX,
                                      buffer->planes[c].offset,
                                      buffer->planes[c].offset, ends[p],
                                      "plane byte ranges overlap");
            }
        }
    }
    qw_native_diag_reset(out_diagnostic);
    return QW_PIXEL_OK;
}

/* ------------------------------------------------------------------------- */
/* Preview conversion helpers                                                */
/* ------------------------------------------------------------------------- */

typedef struct QwNativePixels {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} QwNativePixels;

static QwNativePixels qw_native_pixel_uint(const QwPixelNativeBuffer *b,
                                           uint32_t x, uint32_t y,
                                           uint32_t sample_bytes,
                                           uint32_t maxv,
                                           uint32_t alpha_index) {
    QwNativePixels out;
    out.r = 0u;
    out.g = 0u;
    out.b = 0u;
    out.a = 255u;
    if (b->color_space == QW_PIXEL_COLOR_SPACE_GRAY) {
        uint32_t g = qw_native_read_uint(b, x, y, 0u, sample_bytes, maxv);
        uint32_t a = alpha_index != QW_NATIVE_NO_INDEX
                         ? qw_native_read_uint(b, x, y, alpha_index,
                                               sample_bytes, maxv)
                         : maxv;
        uint8_t g8;
        uint8_t a8;
        if (b->alpha_association == QW_PIXEL_ALPHA_PREMULTIPLIED) {
            g = qw_native_unpremul_u32(g, a, maxv);
        }
        g8 = qw_native_scale_u8(g, maxv);
        a8 = qw_native_scale_u8(a, maxv);
        out.r = g8;
        out.g = g8;
        out.b = g8;
        out.a = a8;
    } else if (b->color_space == QW_PIXEL_COLOR_SPACE_RGB) {
        uint32_t r = qw_native_read_uint(b, x, y, 0u, sample_bytes, maxv);
        uint32_t g = qw_native_read_uint(b, x, y, 1u, sample_bytes, maxv);
        uint32_t bl = qw_native_read_uint(b, x, y, 2u, sample_bytes, maxv);
        uint32_t a = alpha_index != QW_NATIVE_NO_INDEX
                         ? qw_native_read_uint(b, x, y, alpha_index,
                                               sample_bytes, maxv)
                         : maxv;
        if (b->alpha_association == QW_PIXEL_ALPHA_PREMULTIPLIED) {
            r = qw_native_unpremul_u32(r, a, maxv);
            g = qw_native_unpremul_u32(g, a, maxv);
            bl = qw_native_unpremul_u32(bl, a, maxv);
        }
        out.r = qw_native_scale_u8(r, maxv);
        out.g = qw_native_scale_u8(g, maxv);
        out.b = qw_native_scale_u8(bl, maxv);
        out.a = qw_native_scale_u8(a, maxv);
    } else if (b->color_space == QW_PIXEL_COLOR_SPACE_CMYK) {
        uint32_t c = qw_native_read_uint(b, x, y, 0u, sample_bytes, maxv);
        uint32_t m = qw_native_read_uint(b, x, y, 1u, sample_bytes, maxv);
        uint32_t yy = qw_native_read_uint(b, x, y, 2u, sample_bytes, maxv);
        uint32_t k = qw_native_read_uint(b, x, y, 3u, sample_bytes, maxv);
        out.r = (uint8_t)(((255u - c) * (255u - k) + 127u) / 255u);
        out.g = (uint8_t)(((255u - m) * (255u - k) + 127u) / 255u);
        out.b = (uint8_t)(((255u - yy) * (255u - k) + 127u) / 255u);
        out.a = 255u;
    } else if (b->color_space == QW_PIXEL_COLOR_SPACE_YCBCR) {
        double luma = (double)qw_native_read_uint(b, x, y, 0u, sample_bytes,
                                                   maxv);
        double cb = (double)qw_native_read_uint(b, x, y, 1u, sample_bytes,
                                                maxv) -
                    128.0;
        double cr = (double)qw_native_read_uint(b, x, y, 2u, sample_bytes,
                                                maxv) -
                    128.0;
        out.r = qw_native_round_clamped(luma + 1.402 * cr);
        out.g = qw_native_round_clamped(luma - 0.344136 * cb - 0.714136 * cr);
        out.b = qw_native_round_clamped(luma + 1.772 * cb);
        out.a = 255u;
    }
    return out;
}

static QwNativePixels qw_native_pixel_float(const QwPixelNativeBuffer *b,
                                            uint32_t x, uint32_t y,
                                            uint32_t sample_bytes,
                                            uint32_t alpha_index) {
    QwNativePixels out;
    out.r = 0u;
    out.g = 0u;
    out.b = 0u;
    out.a = 255u;
    if (b->color_space == QW_PIXEL_COLOR_SPACE_GRAY) {
        double g = qw_native_read_float(b, x, y, 0u, sample_bytes);
        double a = alpha_index != QW_NATIVE_NO_INDEX
                       ? qw_native_read_float(b, x, y, alpha_index,
                                              sample_bytes)
                       : 1.0;
        uint8_t g8;
        g = qw_native_clamp01(g);
        a = qw_native_clamp01(a);
        if (b->alpha_association == QW_PIXEL_ALPHA_PREMULTIPLIED) {
            g = a > 0.0 ? qw_native_clamp01(g / a) : 0.0;
        }
        g8 = qw_native_srgb_byte(g);
        out.r = g8;
        out.g = g8;
        out.b = g8;
        out.a = alpha_index != QW_NATIVE_NO_INDEX ? qw_native_linear_u8(a)
                                                  : 255u;
    } else if (b->color_space == QW_PIXEL_COLOR_SPACE_RGB) {
        double r = qw_native_read_float(b, x, y, 0u, sample_bytes);
        double g = qw_native_read_float(b, x, y, 1u, sample_bytes);
        double bl = qw_native_read_float(b, x, y, 2u, sample_bytes);
        double a = alpha_index != QW_NATIVE_NO_INDEX
                       ? qw_native_read_float(b, x, y, alpha_index,
                                              sample_bytes)
                       : 1.0;
        r = qw_native_clamp01(r);
        g = qw_native_clamp01(g);
        bl = qw_native_clamp01(bl);
        a = qw_native_clamp01(a);
        if (b->alpha_association == QW_PIXEL_ALPHA_PREMULTIPLIED) {
            if (a > 0.0) {
                r = qw_native_clamp01(r / a);
                g = qw_native_clamp01(g / a);
                bl = qw_native_clamp01(bl / a);
            } else {
                r = 0.0;
                g = 0.0;
                bl = 0.0;
            }
        }
        out.r = qw_native_srgb_byte(r);
        out.g = qw_native_srgb_byte(g);
        out.b = qw_native_srgb_byte(bl);
        out.a = alpha_index != QW_NATIVE_NO_INDEX ? qw_native_linear_u8(a)
                                                  : 255u;
    }
    return out;
}

static QwPixelStatus qw_native_prescan_float(
    const QwPixelNativeBuffer *b, const QwPixelNativePreviewOptions *options,
    uint32_t sample_bytes, uint32_t alpha_index, uint64_t *out_clamped,
    QwPixelNativeDiagnostic *diag) {
    uint64_t clamped = 0u;
    uint32_t x;
    uint32_t y;
    uint32_t c;
    for (y = 0u; y < b->height; ++y) {
        if (options != NULL && options->cancel != NULL &&
            options->cancel(options->cancel_context) != 0) {
            return qw_native_fail(diag, QW_PIXEL_ERR_CANCELLED,
                                  QW_PIXEL_NATIVE_DIAG_CANCELLED,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  y, 0u, "preview cancelled during pre-scan");
        }
        for (x = 0u; x < b->width; ++x) {
            for (c = 0u; c < b->channel_count; ++c) {
                size_t off = qw_native_sample_offset(b, x, y, c, sample_bytes);
                uint32_t bits = qw_native_read_container(
                    b->data + off, b->container_bits,
                    b->endian == QW_PIXEL_ENDIAN_BIG);
                int nonfinite;
                if (b->sample_kind == QW_PIXEL_SAMPLE_FLOAT16) {
                    nonfinite = ((bits >> 10) & 0x1Fu) == 0x1Fu;
                } else {
                    nonfinite = ((bits >> 23) & 0xFFu) == 0xFFu;
                }
                if (nonfinite) {
                    return qw_native_fail(
                        diag, QW_PIXEL_ERR_INVALID_ARGUMENT,
                        QW_PIXEL_NATIVE_DIAG_NONFINITE,
                        b->plane_count == 1u ? 0u : c, c, (uint64_t)off,
                        (uint64_t)bits, 0u,
                        "float sample is NaN or infinity");
                }
                if (b->channel_roles[c] != QW_PIXEL_CHANNEL_EXTRA) {
                    double value = b->sample_kind == QW_PIXEL_SAMPLE_FLOAT16
                                       ? (double)qw_native_half_to_float(
                                             (uint16_t)(bits & 0xFFFFu))
                                       : (double)qw_native_bits_to_float(bits);
                    if (value < 0.0 || value > 1.0) {
                        clamped++;
                    }
                }
            }
            if (b->alpha_association == QW_PIXEL_ALPHA_PREMULTIPLIED &&
                alpha_index != QW_NATIVE_NO_INDEX) {
                double a = qw_native_clamp01(
                    qw_native_read_float(b, x, y, alpha_index, sample_bytes));
                if (a > 0.0) {
                    if (b->color_space == QW_PIXEL_COLOR_SPACE_GRAY) {
                        double g = qw_native_clamp01(
                            qw_native_read_float(b, x, y, 0u, sample_bytes));
                        if (g / a > 1.0) {
                            clamped++;
                        }
                    } else if (b->color_space == QW_PIXEL_COLOR_SPACE_RGB) {
                        uint32_t ch;
                        for (ch = 0u; ch < 3u; ++ch) {
                            double v = qw_native_clamp01(
                                qw_native_read_float(b, x, y, ch,
                                                     sample_bytes));
                            if (v / a > 1.0) {
                                clamped++;
                            }
                        }
                    }
                }
            }
        }
    }
    *out_clamped = clamped;
    return QW_PIXEL_OK;
}

/* ------------------------------------------------------------------------- */
/* Preview                                                                   */
/* ------------------------------------------------------------------------- */

QwPixelStatus qwpixel_native_preview(
    const QwPixelNativeBuffer *buffer, QwPixelImage *out_preview,
    const QwPixelNativePreviewOptions *options,
    QwPixelNativePreviewReport *out_report,
    QwPixelNativeDiagnostic *out_diagnostic) {
    QwPixelStatus status;
    uint32_t sample_bytes;
    uint32_t maxv;
    uint32_t alpha_index;
    uint32_t extra_channels = 0u;
    uint32_t loss = 0u;
    uint32_t loss_allowance = 0u;
    uint32_t cmyk_policy = 0u;
    uint32_t ycbcr_policy = 0u;
    uint64_t clamped = 0u;
    size_t max_pixels;
    size_t max_bytes;
    uint64_t pixels64;
    uint64_t output_bytes64;
    uint32_t x;
    uint32_t y;
    QwPixelOptions alloc_options;

    qw_native_diag_reset(out_diagnostic);
    if (out_report != NULL) {
        memset(out_report, 0, sizeof(*out_report));
        out_report->struct_size = sizeof(*out_report);
    }
    if (out_preview == NULL) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_OUTPUT, QW_NATIVE_NO_INDEX,
                              QW_NATIVE_NO_INDEX, 0u, 0u, 0u,
                              "out_preview is NULL");
    }
    memset(out_preview, 0, sizeof(*out_preview));
    if (options != NULL) {
        uint32_t i;
        if (options->struct_size != 0u &&
            options->struct_size != sizeof(*options)) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_STRUCT_SIZE,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)options->struct_size,
                                  (uint64_t)sizeof(*options),
                                  "preview options struct_size mismatch");
        }
        if (options->reserved0 != 0u) {
            return qw_native_fail(out_diagnostic,
                                  QW_PIXEL_ERR_INVALID_ARGUMENT,
                                  QW_PIXEL_NATIVE_DIAG_FLAGS,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  (uint64_t)options->reserved0, 0u,
                                  "preview options reserved fields must be 0");
        }
        for (i = 0u; i < 4u; ++i) {
            if (options->reserved[i] != 0u) {
                return qw_native_fail(out_diagnostic,
                                      QW_PIXEL_ERR_INVALID_ARGUMENT,
                                      QW_PIXEL_NATIVE_DIAG_FLAGS,
                                      QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX,
                                      0u, options->reserved[i], 0u,
                                      "preview options reserved fields must be 0");
            }
        }
        if ((options->loss_allowance & ~QW_PIXEL_NATIVE_LOSS_ALL) != 0u) {
            return qw_native_fail(
                out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                QW_PIXEL_NATIVE_DIAG_LOSS_ALLOWANCE, QW_NATIVE_NO_INDEX,
                QW_NATIVE_NO_INDEX, 0u,
                (uint64_t)(options->loss_allowance & ~QW_PIXEL_NATIVE_LOSS_ALL),
                (uint64_t)QW_PIXEL_NATIVE_LOSS_ALL,
                "unknown loss allowance bits");
        }
        loss_allowance = options->loss_allowance;
        cmyk_policy = (uint32_t)options->cmyk_policy;
        ycbcr_policy = (uint32_t)options->ycbcr_policy;
    }
    status = qwpixel_native_validate(buffer, out_diagnostic);
    if (status != QW_PIXEL_OK) {
        return status;
    }
    if (cmyk_policy != (uint32_t)QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED &&
        cmyk_policy != (uint32_t)QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
                              QW_PIXEL_NATIVE_DIAG_POLICY,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)cmyk_policy,
                              (uint64_t)QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE,
                              "unsupported CMYK preview policy");
    }
    if (ycbcr_policy != (uint32_t)QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED &&
        ycbcr_policy != (uint32_t)QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
                              QW_PIXEL_NATIVE_DIAG_POLICY,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)ycbcr_policy,
                              (uint64_t)QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL,
                              "unsupported YCbCr preview policy");
    }
    if (buffer->color_space == QW_PIXEL_COLOR_SPACE_CMYK) {
        if (cmyk_policy != (uint32_t)QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE) {
            return qw_native_fail(
                out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
                QW_PIXEL_NATIVE_DIAG_POLICY, QW_NATIVE_NO_INDEX,
                QW_NATIVE_NO_INDEX, 0u, (uint64_t)cmyk_policy,
                (uint64_t)QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE,
                "CMYK preview requires the explicit NAIVE policy");
        }
    } else if (cmyk_policy != (uint32_t)QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_POLICY,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)cmyk_policy, 0u,
                              "cmyk_policy is not applicable to this colour space");
    }
    if (buffer->color_space == QW_PIXEL_COLOR_SPACE_YCBCR) {
        if (ycbcr_policy != (uint32_t)QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL) {
            return qw_native_fail(
                out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
                QW_PIXEL_NATIVE_DIAG_POLICY, QW_NATIVE_NO_INDEX,
                QW_NATIVE_NO_INDEX, 0u, (uint64_t)ycbcr_policy,
                (uint64_t)QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL,
                "YCbCr preview requires the explicit BT601_FULL policy");
        }
    } else if (ycbcr_policy !=
               (uint32_t)QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_INVALID_ARGUMENT,
                              QW_PIXEL_NATIVE_DIAG_POLICY,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              (uint64_t)ycbcr_policy, 0u,
                              "ycbcr_policy is not applicable to this colour space");
    }
    if ((buffer->color_space == QW_PIXEL_COLOR_SPACE_CMYK ||
         buffer->color_space == QW_PIXEL_COLOR_SPACE_YCBCR) &&
        (buffer->sample_kind != QW_PIXEL_SAMPLE_UINT ||
         buffer->container_bits != 8u || buffer->valid_bits != 8u)) {
        return qw_native_fail(
            out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
            QW_PIXEL_NATIVE_DIAG_SAMPLE_KIND, QW_NATIVE_NO_INDEX,
            QW_NATIVE_NO_INDEX, 0u, (uint64_t)buffer->sample_kind, 1u,
            "CMYK/YCbCr preview requires 8-bit unsigned samples");
    }
    alpha_index = QW_NATIVE_NO_INDEX;
    if (buffer->color_space == QW_PIXEL_COLOR_SPACE_GRAY) {
        if (buffer->channel_count == 2u) {
            alpha_index = 1u;
        }
    } else if (buffer->color_space == QW_PIXEL_COLOR_SPACE_RGB) {
        if (buffer->channel_count >= 4u &&
            buffer->channel_roles[3] == QW_PIXEL_CHANNEL_ALPHA) {
            alpha_index = 3u;
        }
        extra_channels = buffer->channel_count - 3u -
                         (alpha_index != QW_NATIVE_NO_INDEX ? 1u : 0u);
    }
    sample_bytes = buffer->container_bits / 8u;
    maxv = qw_native_max_for_bits(buffer->valid_bits);
    if (buffer->sample_kind != QW_PIXEL_SAMPLE_UINT ||
        buffer->valid_bits != 8u) {
        loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_PRECISION;
    }
    if (buffer->sample_kind == QW_PIXEL_SAMPLE_FLOAT16 ||
        buffer->sample_kind == QW_PIXEL_SAMPLE_FLOAT32) {
        loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFER;
    }
    if (buffer->alpha_association == QW_PIXEL_ALPHA_PREMULTIPLIED) {
        loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_ALPHA_UNPREMULTIPLIED;
    }
    if (extra_channels > 0u) {
        loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_EXTRA_CHANNEL_DROPPED;
    }
    if (buffer->color_space == QW_PIXEL_COLOR_SPACE_CMYK ||
        buffer->color_space == QW_PIXEL_COLOR_SPACE_YCBCR) {
        loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFORM;
    }
    if (buffer->icc_profile != NULL) {
        loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_PROFILE_IGNORED;
    }
    max_pixels = options != NULL && options->max_pixels != 0u
                     ? options->max_pixels
                     : QW_PIXEL_DEFAULT_MAX_PIXELS;
    if (options != NULL && options->max_bytes != 0u) {
        max_bytes = options->max_bytes;
    } else if (max_pixels > SIZE_MAX / 4u) {
        max_bytes = SIZE_MAX;
    } else {
        max_bytes = max_pixels * 4u;
    }
    pixels64 = (uint64_t)buffer->width * (uint64_t)buffer->height;
    output_bytes64 = pixels64 * 4u;
    if (pixels64 > (uint64_t)max_pixels ||
        output_bytes64 > (uint64_t)max_bytes ||
        pixels64 > (uint64_t)SIZE_MAX || output_bytes64 > (uint64_t)SIZE_MAX) {
        return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_RESOURCE_LIMIT,
                              QW_PIXEL_NATIVE_DIAG_BUDGET,
                              QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                              pixels64 > (uint64_t)max_pixels
                                  ? pixels64
                                  : output_bytes64,
                              pixels64 > (uint64_t)max_pixels
                                  ? (uint64_t)max_pixels
                                  : (uint64_t)max_bytes,
                              "preview output exceeds max_pixels/max_bytes");
    }
    if (buffer->sample_kind == QW_PIXEL_SAMPLE_FLOAT16 ||
        buffer->sample_kind == QW_PIXEL_SAMPLE_FLOAT32) {
        status = qw_native_prescan_float(buffer, options, sample_bytes,
                                         alpha_index, &clamped,
                                         out_diagnostic);
        if (status != QW_PIXEL_OK) {
            return status;
        }
        if (clamped > 0u) {
            loss |= (uint32_t)QW_PIXEL_NATIVE_LOSS_FLOAT_CLAMPED;
        }
    }
    if ((loss & ~loss_allowance) != 0u) {
        if (out_report != NULL) {
            out_report->loss_flags = loss;
            out_report->cmyk_policy =
                buffer->color_space == QW_PIXEL_COLOR_SPACE_CMYK
                    ? cmyk_policy
                    : 0u;
            out_report->ycbcr_policy =
                buffer->color_space == QW_PIXEL_COLOR_SPACE_YCBCR
                    ? ycbcr_policy
                    : 0u;
            out_report->extra_channels_dropped = extra_channels;
            out_report->source_pixels = pixels64;
            out_report->clamped_samples = clamped;
            out_report->source_valid_bits = buffer->valid_bits;
        }
        return qw_native_fail(
            out_diagnostic, QW_PIXEL_ERR_UNSUPPORTED,
            QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED, QW_NATIVE_NO_INDEX,
            QW_NATIVE_NO_INDEX, 0u, (uint64_t)(loss & ~loss_allowance),
            (uint64_t)loss_allowance,
            "preview requires loss flags that were not authorized");
    }
    qwpixel_options_init(&alloc_options);
    alloc_options.max_pixels = max_pixels;
    alloc_options.max_bytes = max_bytes;
    alloc_options.cancel = options != NULL ? options->cancel : NULL;
    alloc_options.cancel_context =
        options != NULL ? options->cancel_context : NULL;
    status = qwpixel_image_alloc_ex(out_preview, buffer->width,
                                    buffer->height, QW_PIXEL_RGBA32, 0u,
                                    &alloc_options);
    if (status != QW_PIXEL_OK) {
        QwPixelNativeDiagnosticReason reason =
            status == QW_PIXEL_ERR_CANCELLED
                ? QW_PIXEL_NATIVE_DIAG_CANCELLED
                : (status == QW_PIXEL_ERR_OUT_OF_MEMORY
                       ? QW_PIXEL_NATIVE_DIAG_OUTPUT
                       : QW_PIXEL_NATIVE_DIAG_BUDGET);
        return qw_native_fail(
            out_diagnostic, status, reason, QW_NATIVE_NO_INDEX,
            QW_NATIVE_NO_INDEX, 0u, 0u, 0u,
            status == QW_PIXEL_ERR_CANCELLED
                ? "preview cancelled during allocation"
                : (status == QW_PIXEL_ERR_OUT_OF_MEMORY
                       ? "out of memory allocating the preview"
                       : "preview allocation failed its budget"));
    }
    for (y = 0u; y < buffer->height; ++y) {
        uint8_t *row;
        if (options != NULL && options->cancel != NULL &&
            options->cancel(options->cancel_context) != 0) {
            qwpixel_image_release(out_preview);
            return qw_native_fail(out_diagnostic, QW_PIXEL_ERR_CANCELLED,
                                  QW_PIXEL_NATIVE_DIAG_CANCELLED,
                                  QW_NATIVE_NO_INDEX, QW_NATIVE_NO_INDEX, 0u,
                                  y, 0u, "preview cancelled before an output row");
        }
        row = out_preview->pixels + (size_t)y * out_preview->stride;
        for (x = 0u; x < buffer->width; ++x) {
            QwNativePixels px;
            if (buffer->sample_kind == QW_PIXEL_SAMPLE_UINT) {
                px = qw_native_pixel_uint(buffer, x, y, sample_bytes, maxv,
                                          alpha_index);
            } else {
                px = qw_native_pixel_float(buffer, x, y, sample_bytes,
                                           alpha_index);
            }
            row[(size_t)x * 4u] = px.r;
            row[(size_t)x * 4u + 1u] = px.g;
            row[(size_t)x * 4u + 2u] = px.b;
            row[(size_t)x * 4u + 3u] = px.a;
        }
    }
    if (out_report != NULL) {
        out_report->loss_flags = loss;
        out_report->cmyk_policy =
            buffer->color_space == QW_PIXEL_COLOR_SPACE_CMYK ? cmyk_policy
                                                              : 0u;
        out_report->ycbcr_policy =
            buffer->color_space == QW_PIXEL_COLOR_SPACE_YCBCR ? ycbcr_policy
                                                               : 0u;
        out_report->extra_channels_dropped = extra_channels;
        out_report->source_pixels = pixels64;
        out_report->clamped_samples = clamped;
        out_report->source_valid_bits = buffer->valid_bits;
    }
    qw_native_diag_reset(out_diagnostic);
    return QW_PIXEL_OK;
}
