#ifndef QUIREWISE_PIXEL_NATIVE_H
#define QUIREWISE_PIXEL_NATIVE_H

/*
 * Quirewise Pixel - append-only native sample buffer and RGBA8 preview
 * contract (A1-D1).
 *
 * This header is an additive extension of <quirewise/pixel/pixel.h>.  The
 * existing ABI 1 8-bit formats (GRAY8/RGB24/RGBA32/RGBA32_PREMUL), all old
 * symbols, layouts and integer rounding rules are unchanged.  Nothing in this
 * header introduces a dependency on another Quirewise library: ICC/profile
 * bytes are opaque borrowed data, colour spaces are described by enums, and
 * the only runtime dependency remains the C standard library (no libm).
 *
 * ---------------------------------------------------------------------------
 * Native buffer/view
 * ---------------------------------------------------------------------------
 * QwPixelNativeBuffer describes a caller-owned, borrowed, read-only view of
 * native samples.  It is never one of the 8-bit previews.  Pixel never writes
 * to, reallocates or frees the view's data; the caller owns the storage and
 * keeps it alive and unchanged for the duration of a call.  owner_token is an
 * optional opaque token for the caller's own bookkeeping and is never
 * dereferenced.  Output previews returned by qwpixel_native_preview() are
 * separate, library-allocated QwPixelImage values released with
 * qwpixel_image_release().
 *
 * Sample model:
 *   - sample_kind: UINT (unsigned integer in a byte container), FLOAT16
 *     (IEEE 754 binary16) or FLOAT32 (IEEE 754 binary32).
 *   - UINT: container_bits is 8, 16 or 32; valid_bits is one of 8, 10, 12, 16
 *     or 32 and must not exceed container_bits.  Samples are stored in an
 *     integer byte container; valid_bits < container_bits means the container
 *     has unused bits.  bit_alignment is LSB (default; the value occupies the
 *     low valid_bits; unused high bits are ignored) or MSB (the value occupies
 *     the high valid_bits; unused low bits are ignored).  10/12-bit samples
 *     are therefore represented as valid_bits in a 16-bit container; packed
 *     non-byte containers are not part of this revision.
 *   - FLOAT16/FLOAT32: container_bits == valid_bits == 16/32.  bit_alignment is
 *     ignored.  The values are interpreted as linear-light in [0,1] for
 *     colour/grey channels and as linear alpha in [0,1]; see the preview
 *     policy below.
 *   - endian: NONE for single-byte containers; LITTLE or BIG for 16/32-bit
 *     containers.  Multi-byte samples and containers obey it.
 *   - alignment_bytes: 0 means 1.  Otherwise it must be a power of two and
 *     must divide the data pointer address, every plane offset and every
 *     plane stride.  The check is structural; no unaligned access is performed
 *     internally (samples are read with memcpy).
 *
 * Channel semantics:
 *   channel_count is 1..QW_PIXEL_NATIVE_MAX_CHANNELS.  channel_roles gives
 *   the meaning of each channel in storage order.  Supported canonical
 *   layouts are:
 *     GRAY:   [GRAY] or [GRAY, ALPHA]          (colour_space GRAY)
 *     RGB:    [R,G,B] + optional [ALPHA] + zero or more [EXTRA]
 *                                              (colour_space RGB)
 *     CMYK:   [CYAN, MAGENTA, YELLOW, KEY]     (colour_space CMYK, no alpha)
 *     YCBCR:  [LUMA, CB, CR]                   (colour_space YCBCR, no alpha)
 *   ALPHA is optional for GRAY/RGB; when present, alpha_association is
 *   STRAIGHT or PREMULTIPLIED; when absent it must be NONE.  EXTRA channels
 *   (for example a fifth X channel) are allowed only after the optional alpha
 *   of an RGB layout.  Channel order is canonical as above; other orders are
 *   rejected as unsupported/invalid rather than guessed.
 *
 * Layout:
 *   plane_count is either 1 (all channels interleaved in one plane) or
 *   channel_count (one channel per plane, fully planar).  Each used plane
 *   carries an explicit byte offset from data, a row stride, a row height and
 *   a channel count (channel_count for interleaved, 1 for planar).  For every
 *   plane: offset + (height-1)*stride + width*channels*sample_bytes must fit
 *   the complete byte range [data, data + byte_size) and 64-bit arithmetic is
 *   checked for overflow.  stride >= row_bytes; plane ranges must not overlap.
 *   Padding bytes inside a stride and between planes are never interpreted.
 *   This supports e.g. 16-bit planar RGBA with 32-byte rows, 34-byte row
 *   strides and 102-byte plane offsets, and 8-bit rows with arbitrary padding.
 *   Width and height are 1..QW_PIXEL_NATIVE_MAX_DIMENSION (the same per-side
 *   limit as the existing Pixel API).  byte_size is the complete byte extent
 *   of the view; it may be larger than the last used byte but must contain it.
 *
 * Colour/ICC description:
 *   color_space names the base colour model; icc_profile/icc_profile_size is
 *   an optional borrowed read-only ICC profile byte range.  Pixel never parses
 *   or applies the profile (it has no Color dependency).  A non-empty profile
 *   causes the preview loss flag PROFILE_IGNORED; callers that need ICC or
 *   gamma management must use the Color library before/after Pixel.
 *
 * Validation:
 *   qwpixel_native_validate() checks the structural contract above and fills
 *   an optional QwPixelNativeDiagnostic on failure.  All diagnostics are
 *   more specific than a bare boolean: reason, plane/channel index, offending
 *   byte offset, value and limit (UINT32_MAX/UINT64_MAX or 0 when not
 *   applicable) plus a static detail string.  Arithmetic overflow returns
 *   RESOURCE_LIMIT with reason OVERFLOW; an out-of-range dimension returns
 *   RESOURCE_LIMIT with reason DIMENSION; malformed layouts return
 *   INVALID_ARGUMENT; legal layouts this revision cannot preview (for example
 *   a non-canonical channel order or a non-8-bit YCbCr layout) return
 *   UNSUPPORTED.  Validation never reads sample values and never writes the
 *   caller's data (it only checks the data pointer alignment).
 *
 * ---------------------------------------------------------------------------
 * Preview policy (native -> RGBA8)
 * ---------------------------------------------------------------------------
 * qwpixel_native_preview() allocates a new straight RGBA32 QwPixelImage.  The
 * native view is only read.  Output dimensions equal the source dimensions;
 * the output stride is tightly width*4 and its padding is zero (there is no
 * padding).  On success *out_preview is populated and owned by the caller
 * (release with qwpixel_image_release); on every failure *out_preview is
 * reset to zero.  The native bytes are never modified and no preview can be
 * mistaken for native storage.
 *
 * Integer samples:
 *   Each used channel is scaled to 8 bits with round-half-up:
 *       sample8 = floor(v * 255 / (2^valid_bits - 1) + 0.5)
 *   implemented exactly with 64-bit integer arithmetic.  GRAY is replicated
 *   to RGB and alpha is 255 when absent.  RGB/GRAY values are interpreted as
 *   code values (no transfer function, no ICC/gamma).
 *   Premultiplied alpha (integer): before scaling, RGB is un-premultiplied at
 *   the native precision with the existing Pixel rule
 *       a == 0 ? 0 : min(maxv, (p * maxv + a / 2) / a)
 *   and then scaled; the alpha channel is scaled normally.  The result is the
 *   straight preview.  The round trip is lossy by rounding, as documented for
 *   the 8-bit premultiply rule.
 *   CMYK (UINT 8-bit container/valid bits only): naive, no ICC:
 *       R = round_half_up((1-C)(1-K) * 255), likewise G/M/K and B/Y/K;
 *       alpha = 255.  This is the explicit NAIVE policy below.
 *   YCbCr (UINT 8-bit container/valid bits only, channels Y,Cb,Cr): BT.601
 *   full-range only, explicitly selected by ycbcr_policy:
 *       R = Y + 1.402 (Cr-128)
 *       G = Y - 0.344136 (Cb-128) - 0.714136 (Cr-128)
 *       B = Y + 1.772 (Cb-128)
 *   with round-half-up to [0,255] and alpha 255.
 *
 * Floating-point samples:
 *   Values are linear-light.  RGB/GRAY/GRAY+ALPHA: each channel is clamped to
 *   [0,1] and encoded to sRGB with the IEC 61966-2-1 transfer function, then
 *   rounded to 8 bits; alpha is clamped to [0,1] and rounded linearly to
 *   8 bits.  Premultiplied float RGB is divided by clamped alpha (alpha==0
 *   gives RGB=0) before sRGB encoding.  NaN and +/-Inf are rejected for every
 *   channel (including dropped EXTRA channels) with INVALID_ARGUMENT and
 *   reason NONFINITE; no output is produced.  Finite values outside [0,1]
 *   (and premultiplied colour that exceeds alpha) are clamped and reported
 *   with loss flag FLOAT_CLAMPED and a count.  The sRGB encoder uses an exact
 *   precomputed threshold table, so Pixel still needs no libm.
 *
 * Extra channels are dropped from the preview and reported with loss flag
 * EXTRA_CHANNEL_DROPPED and extra_channels_dropped; they remain untouched in
 * the native view.  An ICC profile is not applied and reported with
 * PROFILE_IGNORED.  A float linear->sRGB conversion is reported with
 * COLOR_TRANSFER.  CMYK/YCbCr conversion is reported with COLOR_TRANSFORM plus
 * the policy id in the report.  Any channel whose native precision is not
 * 8 bits (integer valid_bits != 8, or any float kind) is reported with
 * PRECISION.  Premultiplied alpha is reported with ALPHA_UNPREMULTIPLIED.
 *
 * Loss authorization:
 *   QwPixelNativePreviewOptions.loss_allowance is a bitmask of the loss flags
 *   the caller accepts.  If the conversion would set any bit not present in
 *   loss_allowance, preview refuses before allocating or writing: status
 *   UNSUPPORTED, diagnostic reason LOSS_NOT_ALLOWED, and the report is still
 *   filled with the actual loss_flags/counters/policies (so the caller can
 *   decide whether to retry with explicit permission).  Unknown bits in
 *   loss_allowance are INVALID_ARGUMENT.  Zero allowance therefore accepts
 *   only lossless previews (for example 8-bit straight RGB/RGBA/GRAY).
 *   policy ids:
 *     cmyk_policy:  0 = unspecified, 1 = QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE
 *                   (must be selected explicitly for every CMYK source;
 *                    unspecified or any other value is refused, never
 *                   implied by the format).
 *     ycbcr_policy: 0 = unspecified, 1 = QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL
 *                   (must be selected explicitly for every YCbCr source;
 *                    alternative matrices/ranges are not silently chosen).
 *   A policy field set for a non-applicable colour model is INVALID_ARGUMENT.
 *
 * Budgets, cancellation, failure:
 *   max_pixels/max_bytes bound the RGBA8 output (0 selects the existing Pixel
 *   defaults 20,000,000 pixels and 4 * max_pixels bytes).  The output is
 *   checked against these budgets before allocation; a refusal is
 *   RESOURCE_LIMIT with reason BUDGET and no output.  Cancellation follows
 *   the existing Pixel convention: cancel callback returns nonzero, context
 *   is borrowed and called on the calling thread; it is polled before each
 *   source row during the float pre-scan (if any) and before each output row,
 *   and by the internal allocation.  Cancellation returns CANCELLED, releases
 *   any partially built preview and leaves *out_preview zero; it is never
 *   reported as success and the caller may retry.  Validation, NaN/Inf,
 *   policy, loss-authorization, overflow and budget failures happen before any
 *   output allocation/write, so they never partially write the preview or the
 *   native data.  A failed call fills *out_diagnostic and leaves *out_preview
 *   zero.  Independent calls have no global state and may run concurrently on
 *   independent buffers.
 *
 * Preview output is always straight RGBA8; it is not native storage and must
 * not be written back as if it preserved 10/12/16/32-bit, half, float, CMYK,
 * YCbCr or extra-channel data.  Editing/round-tripping at native precision
 * requires the separate native/editor APIs of consuming formats or engines;
 * Pixel never uses the preview as a stored result.
 */

#include <stddef.h>
#include <stdint.h>

#include "quirewise/pixel/pixel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- */
/* Limits and enumerations                                                    */
/* ------------------------------------------------------------------------- */

#define QW_PIXEL_NATIVE_MAX_CHANNELS ((uint32_t)8u)
#define QW_PIXEL_NATIVE_MAX_PLANES ((uint32_t)8u)
/* Native views share the existing per-side limit. */
#define QW_PIXEL_NATIVE_MAX_DIMENSION QW_PIXEL_MAX_DIMENSION

typedef enum QwPixelSampleKind {
    QW_PIXEL_SAMPLE_UINT = 1,
    QW_PIXEL_SAMPLE_FLOAT16 = 2,
    QW_PIXEL_SAMPLE_FLOAT32 = 3
} QwPixelSampleKind;

typedef enum QwPixelEndianness {
    QW_PIXEL_ENDIAN_NONE = 0,
    QW_PIXEL_ENDIAN_LITTLE = 1,
    QW_PIXEL_ENDIAN_BIG = 2
} QwPixelEndianness;

typedef enum QwPixelBitAlignment {
    /* 0 selects LSB when valid_bits < container_bits; ignored otherwise. */
    QW_PIXEL_BIT_ALIGNMENT_DEFAULT = 0,
    QW_PIXEL_BIT_ALIGNMENT_LSB = 1,
    QW_PIXEL_BIT_ALIGNMENT_MSB = 2
} QwPixelBitAlignment;

typedef enum QwPixelChannelRole {
    QW_PIXEL_CHANNEL_GRAY = 1,
    QW_PIXEL_CHANNEL_RED = 2,
    QW_PIXEL_CHANNEL_GREEN = 3,
    QW_PIXEL_CHANNEL_BLUE = 4,
    QW_PIXEL_CHANNEL_ALPHA = 5,
    QW_PIXEL_CHANNEL_CYAN = 6,
    QW_PIXEL_CHANNEL_MAGENTA = 7,
    QW_PIXEL_CHANNEL_YELLOW = 8,
    QW_PIXEL_CHANNEL_KEY = 9,
    QW_PIXEL_CHANNEL_LUMA = 10,
    QW_PIXEL_CHANNEL_CB = 11,
    QW_PIXEL_CHANNEL_CR = 12,
    QW_PIXEL_CHANNEL_EXTRA = 13
} QwPixelChannelRole;

typedef enum QwPixelColorSpace {
    QW_PIXEL_COLOR_SPACE_GRAY = 1,
    QW_PIXEL_COLOR_SPACE_RGB = 2,
    QW_PIXEL_COLOR_SPACE_CMYK = 3,
    QW_PIXEL_COLOR_SPACE_YCBCR = 4
} QwPixelColorSpace;

typedef enum QwPixelAlphaAssociation {
    QW_PIXEL_ALPHA_NONE = 0,
    QW_PIXEL_ALPHA_STRAIGHT = 1,
    QW_PIXEL_ALPHA_PREMULTIPLIED = 2
} QwPixelAlphaAssociation;

/* Only borrowed read-only views are defined in this revision.  The caller
 * owns and releases the storage; Pixel never frees it. */
typedef enum QwPixelNativeOwnership {
    QW_PIXEL_NATIVE_OWNERSHIP_BORROWED = 1
} QwPixelNativeOwnership;

/* ------------------------------------------------------------------------- */
/* Buffer, planes, options, report and diagnostics                           */
/* ------------------------------------------------------------------------- */

/* One plane of a native view.  offset/stride are bytes; height must equal the
 * buffer height; channels is channel_count for the single interleaved plane
 * and 1 for each plane of a fully planar layout. */
typedef struct QwPixelNativePlane {
    uint64_t offset;
    uint64_t stride;
    uint32_t height;
    uint32_t channels;
} QwPixelNativePlane;

/* Caller-owned read-only native sample view.  Start with
 * qwpixel_native_buffer_init(); the caller owns data for the duration of a
 * call and keeps it unchanged.  reserved[] must be zero. */
typedef struct QwPixelNativeBuffer {
    size_t struct_size;
    const uint8_t *data;      /* borrowed, read-only, complete byte range */
    size_t byte_size;         /* complete byte extent of data */
    uint32_t width;
    uint32_t height;
    uint32_t channel_count;
    QwPixelChannelRole channel_roles[QW_PIXEL_NATIVE_MAX_CHANNELS];
    QwPixelSampleKind sample_kind;
    uint32_t container_bits;  /* UINT: 8/16/32; float: 16/32 */
    uint32_t valid_bits;      /* UINT: 8/10/12/16/32 <= container; float == container */
    QwPixelBitAlignment bit_alignment;
    QwPixelEndianness endian;
    uint32_t plane_count;     /* 1 (interleaved) or channel_count (planar) */
    QwPixelNativePlane planes[QW_PIXEL_NATIVE_MAX_PLANES];
    uint32_t alignment_bytes; /* 0 => 1; power of two dividing data/offset/stride */
    QwPixelColorSpace color_space;
    QwPixelAlphaAssociation alpha_association;
    QwPixelNativeOwnership ownership; /* must be BORROWED */
    uint32_t flags;           /* must be 0 */
    const uint8_t *icc_profile; /* optional borrowed read-only bytes */
    size_t icc_profile_size;
    const void *owner_token;  /* optional opaque caller token; never dereferenced */
    uint64_t reserved[4];     /* must be 0 */
} QwPixelNativeBuffer;

/* Explicit colour policies for preview.  Zero means "not selected". */
typedef enum QwPixelNativeCmykPolicy {
    QW_PIXEL_NATIVE_CMYK_POLICY_UNSPECIFIED = 0,
    /* R=(1-C)(1-K), etc.; no ICC profile is applied. */
    QW_PIXEL_NATIVE_CMYK_POLICY_NAIVE = 1
} QwPixelNativeCmykPolicy;

typedef enum QwPixelNativeYcbcrPolicy {
    QW_PIXEL_NATIVE_YCBCR_POLICY_UNSPECIFIED = 0,
    /* BT.601 full-range (Y, Cb, Cr); no ICC profile is applied. */
    QW_PIXEL_NATIVE_YCBCR_POLICY_BT601_FULL = 1
} QwPixelNativeYcbcrPolicy;

/* Preview loss flags.  Every bit set by a conversion is reported and must be
 * authorized in loss_allowance or the preview is refused. */
typedef enum QwPixelNativeLoss {
    QW_PIXEL_NATIVE_LOSS_NONE = 0,
    QW_PIXEL_NATIVE_LOSS_PRECISION = 1u << 0,
    QW_PIXEL_NATIVE_LOSS_ALPHA_UNPREMULTIPLIED = 1u << 1,
    QW_PIXEL_NATIVE_LOSS_EXTRA_CHANNEL_DROPPED = 1u << 2,
    QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFORM = 1u << 3,
    QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFER = 1u << 4,
    QW_PIXEL_NATIVE_LOSS_PROFILE_IGNORED = 1u << 5,
    QW_PIXEL_NATIVE_LOSS_FLOAT_CLAMPED = 1u << 6
} QwPixelNativeLoss;

#define QW_PIXEL_NATIVE_LOSS_ALL                                             \
    ((uint32_t)(QW_PIXEL_NATIVE_LOSS_PRECISION |                             \
                QW_PIXEL_NATIVE_LOSS_ALPHA_UNPREMULTIPLIED |                 \
                QW_PIXEL_NATIVE_LOSS_EXTRA_CHANNEL_DROPPED |                 \
                QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFORM |                       \
                QW_PIXEL_NATIVE_LOSS_COLOR_TRANSFER |                        \
                QW_PIXEL_NATIVE_LOSS_PROFILE_IGNORED |                       \
                QW_PIXEL_NATIVE_LOSS_FLOAT_CLAMPED))

/* Preview options.  Zero fields select defaults; NULL means all defaults;
 * struct_size must be 0 or sizeof.  loss_allowance 0 authorizes no loss.
 * max_pixels/max_bytes bound the RGBA8 output (0 selects Pixel defaults). */
typedef struct QwPixelNativePreviewOptions {
    size_t struct_size;
    QwPixelNativeCmykPolicy cmyk_policy;
    QwPixelNativeYcbcrPolicy ycbcr_policy;
    uint32_t loss_allowance;
    uint32_t reserved0;       /* must be 0 */
    size_t max_pixels;        /* 0 -> QW_PIXEL_DEFAULT_MAX_PIXELS */
    size_t max_bytes;         /* 0 -> 4 * effective max_pixels */
    QwPixelCancelFn cancel;
    void *cancel_context;
    uint64_t reserved[4];     /* must be 0 */
} QwPixelNativePreviewOptions;

/* Filled on every call where out_report is non-NULL.  On a loss refusal the
 * report is filled; on structural/policy/NaN/budget/cancel failures it is
 * zeroed. */
typedef struct QwPixelNativePreviewReport {
    size_t struct_size;
    uint32_t loss_flags;
    uint32_t cmyk_policy;     /* policy used, or 0 when not CMYK */
    uint32_t ycbcr_policy;    /* policy used, or 0 when not YCbCr */
    uint32_t extra_channels_dropped;
    uint64_t source_pixels;
    uint64_t clamped_samples;
    uint32_t source_valid_bits;
    uint32_t reserved[3];
} QwPixelNativePreviewReport;

typedef enum QwPixelNativeDiagnosticReason {
    QW_PIXEL_NATIVE_DIAG_NONE = 0,
    QW_PIXEL_NATIVE_DIAG_NULL_ARGUMENT,
    QW_PIXEL_NATIVE_DIAG_STRUCT_SIZE,
    QW_PIXEL_NATIVE_DIAG_FLAGS,
    QW_PIXEL_NATIVE_DIAG_OWNERSHIP,
    QW_PIXEL_NATIVE_DIAG_DATA,
    QW_PIXEL_NATIVE_DIAG_BYTE_SIZE,
    QW_PIXEL_NATIVE_DIAG_DIMENSION,
    QW_PIXEL_NATIVE_DIAG_CHANNEL_COUNT,
    QW_PIXEL_NATIVE_DIAG_CHANNEL_ROLE,
    QW_PIXEL_NATIVE_DIAG_SAMPLE_KIND,
    QW_PIXEL_NATIVE_DIAG_CONTAINER_BITS,
    QW_PIXEL_NATIVE_DIAG_VALID_BITS,
    QW_PIXEL_NATIVE_DIAG_BIT_ALIGNMENT,
    QW_PIXEL_NATIVE_DIAG_ENDIAN,
    QW_PIXEL_NATIVE_DIAG_ALIGNMENT,
    QW_PIXEL_NATIVE_DIAG_COLOR_SPACE,
    QW_PIXEL_NATIVE_DIAG_CHANNEL_LAYOUT,
    QW_PIXEL_NATIVE_DIAG_ALPHA_ASSOCIATION,
    QW_PIXEL_NATIVE_DIAG_PLANE_COUNT,
    QW_PIXEL_NATIVE_DIAG_PLANE_LAYOUT,
    QW_PIXEL_NATIVE_DIAG_STRIDE,
    QW_PIXEL_NATIVE_DIAG_OFFSET,
    QW_PIXEL_NATIVE_DIAG_OVERFLOW,
    QW_PIXEL_NATIVE_DIAG_OVERLAP,
    QW_PIXEL_NATIVE_DIAG_ICC_PROFILE,
    QW_PIXEL_NATIVE_DIAG_POLICY,
    QW_PIXEL_NATIVE_DIAG_BUDGET,
    QW_PIXEL_NATIVE_DIAG_NONFINITE,
    QW_PIXEL_NATIVE_DIAG_LOSS_NOT_ALLOWED,
    QW_PIXEL_NATIVE_DIAG_LOSS_ALLOWANCE,
    QW_PIXEL_NATIVE_DIAG_CANCELLED,
    QW_PIXEL_NATIVE_DIAG_OUTPUT,
    QW_PIXEL_NATIVE_DIAG_INTERNAL
} QwPixelNativeDiagnosticReason;

/* Diagnostic record for the most recent validate/preview failure.  plane and
 * channel are UINT32_MAX when not applicable; offset/value/limit are 0 when
 * not applicable; detail is a static English string and never needs freeing. */
typedef struct QwPixelNativeDiagnostic {
    size_t struct_size;
    QwPixelNativeDiagnosticReason reason;
    uint32_t plane;
    uint32_t channel;
    uint32_t reserved;        /* always 0 */
    uint64_t offset;
    uint64_t value;
    uint64_t limit;
    const char *detail;       /* static string, never freed */
} QwPixelNativeDiagnostic;

/* ------------------------------------------------------------------------- */
/* Functions                                                                  */
/* ------------------------------------------------------------------------- */

/* Zero a buffer/options/diagnostic/report value and set struct_size.  NULL is
 * accepted and ignored. */
QW_PIXEL_API void qwpixel_native_buffer_init(QwPixelNativeBuffer *buffer);
QW_PIXEL_API void qwpixel_native_preview_options_init(
    QwPixelNativePreviewOptions *options);
QW_PIXEL_API void qwpixel_native_diagnostic_init(
    QwPixelNativeDiagnostic *diagnostic);
QW_PIXEL_API void qwpixel_native_preview_report_init(
    QwPixelNativePreviewReport *report);

/* Static name for a diagnostic reason ("NONE", "STRIDE", ...); "UNKNOWN" for
 * an unknown value.  The pointer is static and must not be freed. */
QW_PIXEL_API const char *qwpixel_native_diagnostic_reason_name(
    QwPixelNativeDiagnosticReason reason);

/* Validate the native view's structural contract and supported channel
 * layout.  Returns OK, INVALID_ARGUMENT, UNSUPPORTED or RESOURCE_LIMIT.
 * out_diagnostic (optional) is filled with a specific reason on failure and
 * reset to NONE on success.  Never reads sample bytes, never writes data. */
QW_PIXEL_API QwPixelStatus qwpixel_native_validate(
    const QwPixelNativeBuffer *buffer,
    QwPixelNativeDiagnostic *out_diagnostic);

/* Convert a validated native view to a new, tight, straight RGBA8 QwPixelImage
 * with the explicit policy/loss contract documented above.  out_preview must
 * be non-NULL; it is zeroed on entry and on every failure, and on success is
 * owned by the caller (qwpixel_image_release).  options may be NULL.  The
 * native buffer is borrowed read-only and is never modified.  Returns OK,
 * INVALID_ARGUMENT, UNSUPPORTED, RESOURCE_LIMIT, CANCELLED or OUT_OF_MEMORY;
 * *out_diagnostic carries the specific reason on failure. */
QW_PIXEL_API QwPixelStatus qwpixel_native_preview(
    const QwPixelNativeBuffer *buffer, QwPixelImage *out_preview,
    const QwPixelNativePreviewOptions *options,
    QwPixelNativePreviewReport *out_report,
    QwPixelNativeDiagnostic *out_diagnostic);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_PIXEL_NATIVE_H */
