#ifndef QUIREWISE_PIXEL_PIXEL_H
#define QUIREWISE_PIXEL_PIXEL_H

/*
 * Quirewise Pixel - standalone raw-pixel algorithms in ISO C11.
 *
 * This library owns generic 8-bit raster operations: pixel format conversion,
 * channel packing/unpacking, arbitrary-stride handling, premultiplied alpha,
 * affine resampling, cropping and alpha compositing.  It contains no image
 * codecs, no file I/O, no fonts, no document model and no PDF semantics
 * (path coverage, text hinting, transparency groups and soft masks belong to
 * their own layers).  It is self-contained: the only dependency is the C
 * standard library.  It never includes or links quirewise-image,
 * quirewise-pdf, quirewise-pdf-sdk, quirewise-cli or any private header.
 *
 * ---------------------------------------------------------------------------
 * Scope and non-goals
 * ---------------------------------------------------------------------------
 * Implemented (all in this release, all exercised by tests):
 *   - GRAY8, RGB24, RGBA32 (straight alpha) and RGBA32_PREMUL (premultiplied
 *     alpha) at 8 bits per channel, row-major top-down.
 *   - Strobed/arbitrary stride on inputs and outputs; output row padding is
 *     always zeroed so results are deterministic and comparable byte-for-byte.
 *   - Lossless format conversions plus defined lossy luma and premultiply
 *     conversions, planar channel unpack/pack, strict-rectangle cropping.
 *   - Exact integer premultiply/unpremultiply with documented error bounds.
 *   - Affine sampling with nearest, bilinear and area/coverage modes, rotation,
 *     shear, up/downscaling, edge clamp or transparent outside, filtering in
 *     premultiplied space (no black/white fringes from transparent samples).
 *   - Porter-Duff source-over compositing of any source format onto any
 *     destination format at any offset, with global opacity.
 *   - Library-owned allocation/release for pixel images, resource budgets and
 *     cancellation polling.
 *
 * Not implemented in this release (explicitly rejected or outside scope; see
 * README.md "Capability matrix" and "Extension list"): codecs and containers,
 * bit depths other than 8, packed/planar source storage with subsampling
 * (YUV, 4:2:2, 1/2/4/16-bit), colour management/ICC, non-RGB channel orders
 * (BGR, BGRA, ARGB), BGRA/16-bit formats, non-source-over blend modes,
 * dithering, mirrored/wrapped edge modes, and multi-threaded execution.
 *
 * ---------------------------------------------------------------------------
 * Pixel storage contract
 * ---------------------------------------------------------------------------
 * Row-major, top-down raster:
 *   - width and height are in pixels, both in [1, QW_PIXEL_MAX_DIMENSION].
 *   - format selects the channel layout; every channel is 8-bit:
 *       QW_PIXEL_GRAY8         one grey sample per pixel;
 *       QW_PIXEL_RGB24         R, G, B bytes per pixel;
 *       QW_PIXEL_RGBA32        R, G, B, A bytes per pixel, straight alpha;
 *       QW_PIXEL_RGBA32_PREMUL R', G', B', A bytes per pixel, premultiplied.
 *   - Row 0 is the top row; rows are stored in increasing y order.
 *   - stride is the byte distance between the starts of consecutive rows and
 *     is at least width * channels.  Padding bytes between the end of a row
 *     and the start of the next row are not interpreted on input; every
 *     output row's padding is written as zero.  Padding bytes may be shared
 *     with another image only by the caller's own arrangement; this library
 *     never
 *     reads or writes outside [pixels, pixels + size).
 *   - size is the number of valid bytes and equals stride * height.  The full
 *     size range must be addressable: stride * height must not overflow
 *     size_t (an overflow is rejected as an invalid argument).
 *   - Image buffers do not overlap each other in any call.  Overlapping
 *     source and destination address ranges are rejected with
 *     QW_PIXEL_ERR_INVALID_ARGUMENT; there is no in-place mode.
 *
 * Alpha and premultiplication:
 *   - QW_PIXEL_RGBA32 is straight (unassociated) alpha: RGB is colour,
 *     A == 0 fully transparent, A == 255 fully opaque.  RGB under A == 0 is
 *     still stored but carries no colour weight in filtering or compositing.
 *   - QW_PIXEL_RGBA32_PREMUL stores R' = round(R*A/255), G' = round(G*A/255),
 *     B' = round(B*A/255) with the documented integer rounding below, and
 *     A unchanged.  Canonical premultiplied pixels satisfy R',G',B' <= A.
 *     Since R*A/255 can be a half-integer for some (R,A), the 8-bit
 *     premultiplied value is quantised: see "Rounding and error bounds".
 *   - Filters (bilinear and area) accumulate colour weighted by alpha
 *     (equivalently, filter premultiplied colour), then divide by the
 *     accumulated alpha for straight output or by the total filter weight
 *     for premultiplied output.  A fully transparent sample therefore never
 *     tints opaque neighbours, regardless of its stored RGB bytes.  This
 *     matches the first-party PDF raster resampler (pdf_resample.c "Filter
 *     in premultiplied space").
 *   - qwpixel_convert drops an alpha channel only when doing so is lossless:
 *     converting an alpha-bearing source to GRAY8/RGB24 succeeds only when
 *     every source pixel has A == 255.  If any pixel has A < 255 the call
 *     returns QW_PIXEL_ERR_UNSUPPORTED and writes nothing.  Callers reduce
 *     partial alpha explicitly with qwpixel_composite (source-over) or by
 *     choosing an alpha-bearing destination.
 *
 * ---------------------------------------------------------------------------
 * Coordinates, sampling and compositing conventions
 * ---------------------------------------------------------------------------
 * Pixels are areas, not points: source pixel (i,j) covers [i,i+1) x [j,j+1)
 * and has centre (i+0.5, j+0.5); the source image covers [0,W] x [0,H].
 * A destination pixel (x,y) likewise has centre (dx,dy) = (x+0.5, y+0.5).
 * The affine matrix maps destination continuous coordinates to source
 * continuous coordinates:
 *
 *     sx = m00*dx + m01*dy + m02
 *     sy = m10*dx + m11*dy + m12
 *
 * Examples: identity (1,0,0, 0,1,0); 2x downscale (2,0,0, 0,2,0) maps a
 * destination pixel to the source footprint centred on (2x+1, 2y+1) with
 * width and height 2; a 90 degree clockwise rotation of an N x N image is
 * (0,1,0, -1,0,N).  For PDF integration: invert the device-space
 * image transform to obtain (u,v) in the unit square, then use
 * sx = u*W, sy = v*H (choose v orientation so that source row 0 is the top
 * row); this library has no PDF knowledge.
 *
 * Sampling modes (QwPixelSampleOptions.mode):
 *   NEAREST   floor(sx), floor(sy); exact pixel conversion (no filtering).
 *   BILINEAR  bilinear interpolation at the destination pixel centre as a
 *             point sample; neighbour indices clamp to the image edges.
 *             Recommended for magnification.
 *   AREA      coverage filter (recommended for minification).  When the
 *             matrix is axis-aligned, i.e. (m01 == 0 && m10 == 0) or
 *             (m00 == 0 && m11 == 0), the exact box average over the
 *             destination pixel's source footprint is computed:
 *             footprint width = |m00| + |m01|, height = |m10| + |m11|,
 *             centred on (sx, sy), with overlap weights per source pixel.
 *             This matches the PDF raster resampler's axis-aligned box
 *             integrator.  For a
 *             rotated/sheared matrix, the footprint parallelogram is
 *             integrated by adaptive bilinear supersampling:
 *               nx = clamp(ceil(hypot(m00,m10)), 1, 16)
 *               ny = clamp(ceil(hypot(m01,m11)), 1, 16)
 *             and for a destination pixel whose footprint touches or crosses
 *             the source border (sx < half_w || sx > W-half_w || sy < half_h
 *             || sy > H-half_h) both nx and ny are at least 4.  Each of the
 *             nx*ny sub-samples at destination offsets ((i+0.5)/nx-0.5,
 *             (j+0.5)/ny-0.5) is mapped through the matrix and point-sampled
 *             bilinearly; total weight is nx*ny.  This mirrors the PDF raster
 *             resampler's general-affine path for generic pixels (without PDF
 *             masks,
 *             decode arrays, CMYK or bilevel handling).
 *             NOTE: for a 2x axis-aligned magnification, AREA reduces to
 *             block replication (each destination footprint lies inside one
 *             source pixel); use BILINEAR when smooth magnification is
 *             wanted.  A degenerate axis-aligned footprint (zero width or
 *             height) produces zero output.
 *   Edge handling (QwPixelSampleOptions.edge):
 *     CLAMP        source positions outside [0,W]x[0,H] clamp to the border
 *                  (edge replication); bilinear neighbours also clamp.
 *     TRANSPARENT  a NEAREST sample outside the image yields transparent
 *                  output; a BILINEAR point sample outside [0,W)x[0,H) yields
 *                  transparent; AREA only integrates the footprint part
 *                  inside the image.  "Transparent" contributes zero alpha
 *                  and zero colour while its filter weight still counts in
 *                  the total weight, so alpha becomes the covered fraction
 *                  and straight colour is normalised by covered alpha.
 *                  For a destination without alpha, colour is the
 *                  alpha-weighted average of covered samples (never darkened
 *                  by uncovered area); if nothing is covered the output is 0.
 *   Output encoding: alpha destinations receive alpha = round(255*A_sum/W_total)
 *   where W_total is the total filter weight (1 for NEAREST/BILINEAR per
 *   destination pixel; footprint area for axis-aligned AREA; nx*ny for
 *   rotated/sheared AREA).  Straight colour is round(255*C_sum/A_sum), or 0
 *   when A_sum == 0.  Premultiplied colour is round(255*C_sum/W_total),
 *   clamped to [0, alpha].  Colour from RGB24/RGBA32 sources is filtered in
 *   RGB and only then converted to GRAY8 by the integer luma rule; GRAY8
 *   sources replicate grey into R,G,B.
 *
 * Compositing (qwpixel_composite):
 *   Source-over: destination = source over destination at offset (x,y);
 *   source pixels outside the destination are clipped; destination pixels
 *   outside the source rectangle are unchanged.  Source and destination may
 *   use any format.  A GRAY8 source replicates grey to RGB for RGB/RGBA
 *   destinations; an RGB/RGBA source is reduced with the integer luma rule
 *   for a GRAY8 destination; alpha is used, never silently dropped.  Source
 *   and destination are normalised to straight colour first when needed.
 *   With opacity o (options.opacity; 0 selects the default 255):
 *     sA = source alpha (255 for GRAY8/RGB24)
 *     sAe = round(sA * o / 255) = (2*sA*o + 255) / 510   (integer /)
 *     If sAe == 0 the destination pixel is unchanged (bit-exact).
 *     dA = destination alpha (255 when the destination has no alpha)
 *     D  = sAe*255 + dA*(255 - sAe)                       (0..65025)
 *   Straight / opaque destination:
 *     outA = (D + 127) / 255
 *     Nc   = sAe*255*sC + dA*(255 - sAe)*dC
 *     outC = (2*Nc + D) / (2*D)        (0 when D == 0)
 *   No-alpha destination (dA == 255):
 *     outC = (2*(sAe*sC + (255 - sAe)*dC) + 255) / 510
 *   Premultiplied destination (dP = stored premultiplied destination bytes):
 *     S    = (2*sC*sAe + 255) / 510
 *     outP = S + (2*dP*(255 - sAe) + 255) / 510, clamped to [0, outA]
 *     outA = sAe + (2*dA*(255 - sAe) + 255) / 510
 *   The formula is the generalisation of the integer blend used by Image's
 *   WebP animation canvas (image_decode.c:webp_blend_pixel).  For straight
 *   destinations it is the exact integer form of
 *   (sAe*sC + (1-sAe/255)*dA*dC) / (sAe + (1-sAe/255)*dA) with each integer
 *   multiply/divide rounded half up; premultiplied destinations avoid an
 *   unpremultiply/re-premultiply round trip and can differ by 1 from routing
 *   through straight form.  Alpha values use the same half-up rule.
 *
 * ---------------------------------------------------------------------------
 * Rounding and error bounds
 * ---------------------------------------------------------------------------
 * Integer rules (all exact, round-half-up; independent of platform):
 *   luma GRAY8  Y = (77*R + 150*G + 29*B + 128) >> 8
 *                    (integer BT.601 weights 77/150/29, denominator 256;
 *                     (v,v,v) -> v exactly; pure green 255 -> 149)
 *   premultiply P = (C*A + 127) / 255          (integer /)
 *   unpremult P   = A == 0 ? 0 : min(255, (P*255 + A/2) / A)
 *   composite     as listed above; alpha (D+127)/255
 * Bounds (exhaustively verified over all 65,536 (C,A) pairs; see
 * tests/pixel_test.c and the other test suites):
 *   |P - C*A/255| <= 0.498039 code  (< 0.5 code, < 0.196% of full scale)
 *   |unpremult - P*255/A| <= 0.5 code for canonical P <= A
 *   straight -> premul -> straight round-trip error for alpha A >= 1 is at
 *   most ceil((255-A)/(2A)) codes: A=1 -> 127, A=2 -> 64, A=8 -> 16,
 *   A=32 -> 4, A=64 -> 2, A>=128 -> 1, A=255 -> 0.  For A=0 the RGB colour
 *   is discarded by definition (premultiplied colour is zero).
 *   A round trip through premultiplied storage is therefore lossless for
 *   A = 255 and lossy by the bound above for 0 < A < 255; do not use it as a
 *   lossless storage codec.  Prefer filtering/compositing in premultiplied
 *   space rather than converting back and forth.
 *   For a premultiplied source in BILINEAR/AREA mode the straight output is
 *   derived from the double ratio C_sum/A_sum; where the exact ratio ends in
 *   .5 this double rounding can differ by one code from the integer
 *   unpremultiply rule above (76 of the 32,896 canonical (P,A) pairs with
 *   P <= A are affected).  NEAREST mode always uses the exact integer
 *   conversion, and
 *   premultiplied output never goes through unpremultiply.
 * Resampling (BILINEAR/AREA) accumulates in IEEE-754 double and rounds the
 *   final byte value half up: clamp(floor(v*255 + 0.5), 0, 255).  No fast
 *   math, no fused-multiply assumptions in the reference build.  Integer
 *   operations and luma are exact across platforms; double accumulation is
 *   deterministic for a given build and input (row-major summation order),
 *   but cross-compiler/cross-architecture bit-exactness is not claimed for
 *   the fractional bilinear/area paths.  The tests pin reference bytes for
 *   the documented build (Windows x64, GCC 15.2.0) with tolerances only
 *   where the contract allows rounding (composite premul route, W-reference
 *   comparison).
 *   Rounding of alpha is performed from the same unrounded double sum as the
 *   colour, so a half-transparent result is round-half-up of the exact
 *   coverage, not a second rounding of an already rounded channel.
 *
 * ---------------------------------------------------------------------------
 * Ownership, error and cancellation contract
 * ---------------------------------------------------------------------------
 *   - All functions returning QwPixelStatus return QW_PIXEL_OK (0) on
 *     success and a negative value on failure.  Success is never 1.
 *     qwpixel_image_is_valid, qwpixel_format_has_alpha and
 *     qwpixel_format_is_premultiplied are boolean predicates (1/0).
 *   - qwpixel_image_alloc/_ex allocate the pixel buffer on the C heap and
 *     write all fields of *out.  Release with qwpixel_image_release().  The
 *     release function accepts NULL, frees pixels, and zeroes the struct;
 *     releasing a zeroed struct again is safe.  A caller must release a
 *     previously owned image before reusing its struct for another alloc.
 *     No custom allocator hooks exist in ABI 1.
 *   - qwpixel_image_alloc/_ex reset *out to all zero on every failure,
 *     including budget, cancellation and allocation failure.
 *   - Operations whose destination is caller-provided (QwPixelImage *dst or
 *     QwPixelPlane[]) never allocate.  They validate all arguments, formats,
 *     dimensions, overlap, budgets and pre-start cancellation before writing;
 *     a failure in that validation phase leaves the destination untouched.
 *     If cancellation is observed after processing one or more rows, earlier
 *     rows/outputs may already have been written; the call still returns
 *     QW_PIXEL_ERR_CANCELLED and the destination content must be discarded.
 *     CANCELLED is never reported as success.
 *   - Every operation that writes a destination zeroes all row padding bytes
 *     of that destination.  Packed/unpacked planes likewise zero padding.
 *     Active pixels are written for every destination pixel (sampling), the
 *     cropped rectangle (crop), the converted image (convert/premultiply/
 *     unpack/pack) or the source-overlap rectangle (composite).  Padding of
 *     rows outside the composite rectangle is still zeroed.
 *   - On error in an operation with caller-provided destination, no
 *     out-of-range byte is ever written; tests use guard bytes around every
 *     buffer in the fuzz smoke test.
 *   - Cancellation callback: int (*)(void *context), returns nonzero to
 *     request stop; the context is borrowed and must outlive the call; the
 *     callback runs on the calling thread.
 *       * image_alloc_ex: polled before allocation and again after a
 *         successful allocation (if cancelled then, the buffer is freed and
 *         the output zeroed).
 *       * sample_affine: polled before each destination row (so a cancel
 *         observed before row 0 writes nothing); rows already completed stay.
 *       * composite: polled before each destination row that the source
 *         rectangle overlaps (rows fully outside the source are not polled);
 *         a destination with no overlap completes without writing.
 *     Cancellation granularity is one destination row; a single row is not
 *     interrupted mid-row.  Callers that need finer cancellation should
 *     sample/composite in bands (see the banding consistency rule below).
 *   - Resource budgets (QwPixelOptions / QwPixelSampleOptions):
 *       max_pixels == 0 selects QW_PIXEL_DEFAULT_MAX_PIXELS (20,000,000).
 *       max_bytes  == 0 selects 4 * effective max_pixels.
 *       A caller may pass a stricter or looser explicit bound; width and
 *       height are always capped by QW_PIXEL_MAX_DIMENSION (32768).
 *     image_alloc_ex checks width*height <= max_pixels and the resulting
 *     stride*height <= max_bytes before allocating.
 *     sample_affine checks destination width*height <= max_pixels and
 *     destination stride*height <= max_bytes before writing.
 *     Exceeding a budget returns QW_PIXEL_ERR_RESOURCE_LIMIT (not OOM).
 *     Allocation failure returns QW_PIXEL_ERR_OUT_OF_MEMORY.
 *   - Options structs: struct_size must be 0 or sizeof(struct); any other
 *     value is QW_PIXEL_ERR_INVALID_ARGUMENT.  Zero-initialised options mean
 *     "all defaults"; *_options_init() fills struct_size and defaults and
 *     accepts NULL.  A NULL options pointer means all defaults.
 *   - qwpixel_sample_options_init: mode = AREA, edge = CLAMP, budgets 0
 *     (defaults), no cancel.  qwpixel_composite_options_init: opacity = 255,
 *     no cancel.
 *   - qwpixel_image_is_valid: 1 when pixels != NULL, format is known,
 *     width/height in [1, 32768], stride >= width*channels (no overflow),
 *     size == stride*height (no overflow); otherwise 0.  It does not inspect
 *     pixel values or premultiplied invariants.
 *   - Format applicability:
 *       convert: all pairs except alpha-bearing source -> non-alpha target
 *                when any source pixel has A < 255 (UNSUPPORTED); an
 *                all-opaque alpha source may be converted to GRAY8/RGB24
 *                losslessly.  Same dimensions required.
 *       premultiply: source RGBA32, destination RGBA32_PREMUL, same dims;
 *                other formats -> UNSUPPORTED.
 *       unpremultiply: source RGBA32_PREMUL, destination RGBA32, same dims;
 *                other formats -> UNSUPPORTED.
 *       pack/unpack: any format; plane_count must equal the channel count;
 *                channel order GRAY8: [Y]; RGB24: [R,G,B];
 *                RGBA32/RGBA32_PREMUL: [R,G,B,A] (bytes as stored).
 *       crop: destination must have the same format and exact crop size;
 *                rectangle must lie completely inside the source.
 *       composite: any source format onto any destination format.
 *       sample_affine: alpha source requires an alpha destination
 *                (otherwise UNSUPPORTED, even when every source pixel is
 *                opaque, because filtering can create partial coverage);
 *                non-alpha source may target any format.  Destination
 *                dimensions define the output rectangle.
 *   - No partial result is returned as success; OOM/validation failures never
 *     leave library allocations behind.
 *
 * ---------------------------------------------------------------------------
 * Threading and ABI
 * ---------------------------------------------------------------------------
 * The library has no global mutable state; independent calls on independent
 * images may run concurrently.  A single QwPixelImage value must not be
 * mutated by one call while another call reads it.  ABI 1 is the first
 * release; QUIREWISE_PIXEL_ABI_VERSION is bumped for incompatible changes to
 * declarations or the storage/rounding contract.  qwpixel_abi_version()
 * reports the value compiled into the linked library; compare it with the
 * header value to detect a mismatched library.  qwpixel_version_string()
 * returns "MAJOR.MINOR.PATCH".
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Public symbol visibility / DLL import-export.
 * QUIREWISE_PIXEL_SHARED is defined by the installed shared-library target;
 * QUIREWISE_PIXEL_BUILDING_SHARED is defined while building it.  Only the
 * functions declared below are part of the exported ABI. */
#if defined(_WIN32)
#  if defined(QUIREWISE_PIXEL_BUILDING_SHARED)
#    define QW_PIXEL_API __declspec(dllexport)
#  elif defined(QUIREWISE_PIXEL_SHARED)
#    define QW_PIXEL_API __declspec(dllimport)
#  else
#    define QW_PIXEL_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define QW_PIXEL_API __attribute__((visibility("default")))
#else
#  define QW_PIXEL_API
#endif

/* ------------------------------------------------------------------------- */
/* Version, ABI and limits                                                    */
/* ------------------------------------------------------------------------- */

#define QUIREWISE_PIXEL_VERSION_MAJOR 1
#define QUIREWISE_PIXEL_VERSION_MINOR 0
#define QUIREWISE_PIXEL_VERSION_PATCH 0
#define QUIREWISE_PIXEL_VERSION_STRING "1.0.0"

/* Bumped only for ABI-incompatible changes to the declarations and contracts
 * in this header. */
#define QUIREWISE_PIXEL_ABI_VERSION 1u

/* Hard image side limit; also the default resource-budget basis. */
#define QW_PIXEL_MAX_DIMENSION ((uint32_t)32768u)
/* Default budgets when the corresponding option field is zero. */
#define QW_PIXEL_DEFAULT_MAX_PIXELS ((size_t)20000000u)
#define QW_PIXEL_DEFAULT_MAX_BYTES ((size_t)80000000u)

QW_PIXEL_API uint32_t qwpixel_abi_version(void);
QW_PIXEL_API const char *qwpixel_version_string(void);

/* ------------------------------------------------------------------------- */
/* Status                                                                     */
/* ------------------------------------------------------------------------- */

/* Stable negative codes using the same numeric values as the wider
 * Quirewise status taxonomy so adapters map them without a table:
 *   -1 invalid argument, -2 out of memory, -5 unsupported, -11 resource
 *   limit, -12 cancelled, -14 internal.  Status 0 is success. */
typedef enum QwPixelStatus {
    QW_PIXEL_OK = 0,
    QW_PIXEL_ERR_INVALID_ARGUMENT = -1,
    QW_PIXEL_ERR_OUT_OF_MEMORY = -2,
    QW_PIXEL_ERR_UNSUPPORTED = -5,
    QW_PIXEL_ERR_RESOURCE_LIMIT = -11,
    QW_PIXEL_ERR_CANCELLED = -12,
    QW_PIXEL_ERR_INTERNAL = -14
} QwPixelStatus;

/* "OK", "INVALID_ARGUMENT", "OUT_OF_MEMORY", "UNSUPPORTED",
 * "RESOURCE_LIMIT", "CANCELLED", "INTERNAL"; "UNKNOWN" otherwise.  The
 * returned pointer is static and must not be freed. */
QW_PIXEL_API const char *qwpixel_status_name(QwPixelStatus status);

/* ------------------------------------------------------------------------- */
/* Formats, images and options                                                */
/* ------------------------------------------------------------------------- */

/* Channel layout; every channel is 8 bits.  QW_PIXEL_RGBA32 is straight alpha,
 * QW_PIXEL_RGBA32_PREMUL is premultiplied alpha (R',G',B' <= A). */
typedef enum QwPixelFormat {
    QW_PIXEL_GRAY8 = 1,
    QW_PIXEL_RGB24 = 2,
    QW_PIXEL_RGBA32 = 3,
    QW_PIXEL_RGBA32_PREMUL = 4
} QwPixelFormat;

/* Number of channels (1, 3 or 4); 0 for an unknown format. */
QW_PIXEL_API uint32_t qwpixel_format_channels(QwPixelFormat format);
/* 1 for RGBA32/RGBA32_PREMUL, 0 otherwise (including unknown formats). */
QW_PIXEL_API int qwpixel_format_has_alpha(QwPixelFormat format);
/* 1 only for RGBA32_PREMUL. */
QW_PIXEL_API int qwpixel_format_is_premultiplied(QwPixelFormat format);

/* Owned raster.  Start with {0}; release with qwpixel_image_release().
 * Row-major, top-down; see the storage contract at the top of this file. */
typedef struct QwPixelImage {
    uint8_t *pixels;      /* owned; row-major, top-down, size bytes */
    size_t size;          /* == stride * height */
    size_t stride;        /* bytes per row, >= width * channels */
    uint32_t width;
    uint32_t height;
    QwPixelFormat format;
} QwPixelImage;

/* One planar channel.  data row-major, top-down, size == stride * height,
 * stride >= width.  Used by qwpixel_unpack/qwpixel_pack; caller-owned. */
typedef struct QwPixelPlane {
    uint8_t *data;
    size_t stride;
    size_t size;
} QwPixelPlane;

/* Cancellation callback: return nonzero to request cancellation.  Polled at
 * the boundaries documented above; context is borrowed, runs on the calling
 * thread. */
typedef int (*QwPixelCancelFn)(void *context);

/* Budgets and cancellation for allocation.  Zero fields select defaults;
 * NULL options means all defaults; struct_size must be 0 or sizeof. */
typedef struct QwPixelOptions {
    size_t struct_size;
    size_t max_pixels;        /* 0 -> QW_PIXEL_DEFAULT_MAX_PIXELS */
    size_t max_bytes;         /* 0 -> 4 * effective max_pixels */
    QwPixelCancelFn cancel;
    void *cancel_context;
} QwPixelOptions;

/* Affine matrix mapping destination continuous coordinates to source
 * continuous coordinates:
 *     sx = m00*dx + m01*dy + m02
 *     sy = m10*dx + m11*dy + m12
 * Destination pixel (x,y) has centre (x+0.5, y+0.5).  All entries must be
 * finite (no NaN/Inf); other values are rejected as INVALID_ARGUMENT. */
typedef struct QwPixelAffine {
    double m00, m01, m02;
    double m10, m11, m12;
} QwPixelAffine;

/* Sampling mode.  0 selects the default AREA. */
typedef enum QwPixelSampleMode {
    QW_PIXEL_SAMPLE_DEFAULT = 0,
    QW_PIXEL_SAMPLE_NEAREST = 1,
    QW_PIXEL_SAMPLE_BILINEAR = 2,
    QW_PIXEL_SAMPLE_AREA = 3
} QwPixelSampleMode;

/* Edge handling.  0 selects the default CLAMP. */
typedef enum QwPixelEdgeMode {
    QW_PIXEL_EDGE_DEFAULT = 0,
    QW_PIXEL_EDGE_CLAMP = 1,
    QW_PIXEL_EDGE_TRANSPARENT = 2
} QwPixelEdgeMode;

/* Sampling options.  Zero fields select defaults; NULL options means all
 * defaults; struct_size must be 0 or sizeof.  max_pixels/max_bytes bound the
 * destination (output) image. */
typedef struct QwPixelSampleOptions {
    size_t struct_size;
    QwPixelSampleMode mode;   /* 0 -> AREA */
    QwPixelEdgeMode edge;     /* 0 -> CLAMP */
    size_t max_pixels;        /* 0 -> QW_PIXEL_DEFAULT_MAX_PIXELS */
    size_t max_bytes;         /* 0 -> 4 * effective max_pixels */
    QwPixelCancelFn cancel;
    void *cancel_context;
} QwPixelSampleOptions;

/* Composite options.  Zero fields select defaults; NULL options means all
 * defaults; struct_size must be 0 or sizeof.  opacity == 0 selects the
 * default 255 (fully opaque); 1..255 scales the source alpha.
 * (opacity 0 is therefore not "fully transparent"; skip the call instead.) */
typedef struct QwPixelCompositeOptions {
    size_t struct_size;
    uint8_t opacity;
    QwPixelCancelFn cancel;
    void *cancel_context;
} QwPixelCompositeOptions;

/* Fill options with struct_size and defaults.  NULL is accepted and ignored. */
QW_PIXEL_API void qwpixel_options_init(QwPixelOptions *options);
QW_PIXEL_API void qwpixel_sample_options_init(QwPixelSampleOptions *options);
QW_PIXEL_API void qwpixel_composite_options_init(
    QwPixelCompositeOptions *options);

/* Boolean layout predicate (1 valid, 0 invalid); not a status code.  Checks
 * the structural contract only, not pixel values. */
QW_PIXEL_API int qwpixel_image_is_valid(const QwPixelImage *image);

/* ------------------------------------------------------------------------- */
/* Allocation and ownership                                                   */
/* ------------------------------------------------------------------------- */

/*
 * Allocate an owned image of width x height in the given format.
 * stride == 0 selects the tight stride (width * channels); otherwise stride
 * must be >= width * channels.  The whole buffer (including row padding) is
 * zero-initialised.  size is set to stride * height.
 *
 * On success *out is fully populated and owned by the caller.  On any failure
 * *out is reset to all zero.  out must be non-NULL; a previously owned image
 * must be released before reusing its struct.  qwpixel_image_alloc() applies
 * the default budgets; qwpixel_image_alloc_ex() also accepts budgets and
 * cancellation.  width/height outside [1, 32768], an unknown format, a
 * too-small stride, a stride*height overflow or an unsupported struct_size
 * returns INVALID_ARGUMENT.  A budget overrun returns RESOURCE_LIMIT before
 * allocation.  Cancellation returns CANCELLED and frees any buffer.
 */
QW_PIXEL_API QwPixelStatus qwpixel_image_alloc(QwPixelImage *out,
                                               uint32_t width,
                                               uint32_t height,
                                               QwPixelFormat format,
                                               size_t stride);
QW_PIXEL_API QwPixelStatus qwpixel_image_alloc_ex(
    QwPixelImage *out, uint32_t width, uint32_t height, QwPixelFormat format,
    size_t stride, const QwPixelOptions *options);

/* Release pixels and reset the struct to zero.  NULL is accepted; calling
 * again on a zeroed/released value is safe.  Never pass a buffer not obtained
 * from qwpixel_image_alloc/_ex. */
QW_PIXEL_API void qwpixel_image_release(QwPixelImage *image);

/* ------------------------------------------------------------------------- */
/* Format conversion and premultiplied alpha                                  */
/* ------------------------------------------------------------------------- */

/*
 * Convert src into dst.  Both must be valid images with equal width and
 * height; dst may have a different stride and a different format; row padding
 * of dst is zeroed.  Supported format pairs:
 *   - GRAY8 -> any format (grey replicated; alpha 255 for alpha targets);
 *   - RGB24 -> GRAY8 (integer luma), RGB24, RGBA32, RGBA32_PREMUL;
 *   - RGBA32 -> RGBA32 (copy), RGBA32_PREMUL (premultiply); GRAY8/RGB24 only
 *     when every source pixel has A == 255 (otherwise UNSUPPORTED);
 *   - RGBA32_PREMUL -> RGBA32_PREMUL (copy), RGBA32 (unpremultiply);
 *     GRAY8/RGB24 only when every source pixel has A == 255 (otherwise
 *     UNSUPPORTED).
 * An alpha-bearing source with any A < 255 is never reduced to a non-alpha
 * format by convert; callers use qwpixel_composite explicitly.  Same-format
 * conversion is a byte copy of active pixels (so premultiplied bytes
 * round-trip exactly).  Exact integer rounding rules are documented at the
 * top of this file.
 */
QW_PIXEL_API QwPixelStatus qwpixel_convert(const QwPixelImage *src,
                                           QwPixelImage *dst);

/* Straight RGBA32 -> premultiplied RGBA32_PREMUL (same dimensions, any
 * strides).  Any other format pair returns UNSUPPORTED.  P = (C*A+127)/255;
 * canonical output satisfies P <= A; A=0 gives P=0; A=255 gives P=C. */
QW_PIXEL_API QwPixelStatus qwpixel_premultiply(const QwPixelImage *src,
                                               QwPixelImage *dst);

/* Premultiplied RGBA32_PREMUL -> straight RGBA32 (same dimensions, any
 * strides).  Any other format pair returns UNSUPPORTED.
 * C = A==0 ? 0 : min(255, (P*255 + A/2) / A); inputs with P > A are clamped
 * to 255 (canonical premultiplied input has P <= A). */
QW_PIXEL_API QwPixelStatus qwpixel_unpremultiply(const QwPixelImage *src,
                                                 QwPixelImage *dst);

/* ------------------------------------------------------------------------- */
/* Planar channel unpack / pack                                               */
/* ------------------------------------------------------------------------- */

/*
 * Unpack interleaved src pixels into plane_count planar channels.
 * plane_count must equal qwpixel_format_channels(src->format); planes[0..]
 * are caller-owned with stride >= width and size == stride * height.  Channel
 * order is grey; R,G,B; R,G,B,A (premultiplied bytes stay as stored).  Plane
 * padding bytes are zeroed.  src must not overlap any plane buffer.  On
 * validation failure nothing is written.
 */
QW_PIXEL_API QwPixelStatus qwpixel_unpack(const QwPixelImage *src,
                                          QwPixelPlane *planes,
                                          size_t plane_count);

/*
 * Pack planar channels into interleaved dst pixels.  plane_count must equal
 * qwpixel_format_channels(dst->format); each plane has stride >= dst->width
 * and size == stride * dst->height.  dst->format may be any supported format
 * (bytes are stored in channel order; premultiplied formats require the
 * caller to supply already-premultiplied planes).  dst row padding is zeroed.
 * No plane may overlap dst.  On validation failure nothing is written.
 */
QW_PIXEL_API QwPixelStatus qwpixel_pack(const QwPixelPlane *planes,
                                        size_t plane_count,
                                        QwPixelImage *dst);

/* ------------------------------------------------------------------------- */
/* Cropping                                                                   */
/* ------------------------------------------------------------------------- */

/*
 * Copy the rectangle (x, y, width, height) of src into dst.  dst must have the
 * same format, width == width, height == height and a valid stride.  The
 * rectangle must lie completely inside src: x >= 0, y >= 0,
 * x + width <= src->width and y + height <= src->height, with width and
 * height > 0; otherwise INVALID_ARGUMENT (no partial or out-of-bounds crop).
 * Active pixels are copied byte-for-byte and dst row padding is zeroed.
 * src and dst must not overlap.
 */
QW_PIXEL_API QwPixelStatus qwpixel_crop(const QwPixelImage *src,
                                        QwPixelImage *dst,
                                        int32_t x, int32_t y,
                                        uint32_t width, uint32_t height);

/* ------------------------------------------------------------------------- */
/* Alpha compositing                                                          */
/* ------------------------------------------------------------------------- */

/*
 * Composite src over *dst at offset (x, y) using Porter-Duff source-over.
 * (x, y) are the destination coordinates of the source's top-left pixel;
 * negative offsets and offsets beyond the destination are clipped.  dst is
 * read-modify-write and must be valid; src is borrowed.  Formats may differ;
 * see the colour/alpha conversion and integer formulas at the top of this
 * file.  Source pixels outside dst are ignored; destination pixels outside
 * the source rectangle are left unchanged.  All dst row padding is zeroed.
 * options may be NULL; opacity default is 255; a fully transparent effective
 * source leaves dst pixels bit-exact unchanged.  Cancellation is polled before
 * each destination row that overlaps the source; see the cancellation
 * contract.  src and dst must not overlap.
 */
QW_PIXEL_API QwPixelStatus qwpixel_composite(
    QwPixelImage *dst, const QwPixelImage *src, int32_t x, int32_t y,
    const QwPixelCompositeOptions *options);

/* ------------------------------------------------------------------------- */
/* Affine sampling                                                            */
/* ------------------------------------------------------------------------- */

/*
 * Resample src into dst through affine, honouring mode and edge handling.
 * dst defines the output rectangle (dst->width x dst->height) and its format;
 * dst row padding is zeroed.  src and dst must not overlap.  Alpha-bearing
 * sources require an alpha-bearing destination (UNSUPPORTED otherwise);
 * non-alpha sources may target any format.  See "Coordinates, sampling and
 * compositing conventions" above for the matrix meaning, modes, edge rules,
 * filter weights and output encoding, and "Rounding and error bounds" for
 * the double/round-half-up rule.  A matrix with any NaN/Inf entry, an unknown
 * mode/edge value, or an unsupported struct_size returns INVALID_ARGUMENT.
 * Destination pixels/bytes are checked against the effective budgets before
 * writing; cancellation is polled before each destination row.
 */
QW_PIXEL_API QwPixelStatus qwpixel_sample_affine(
    const QwPixelImage *src, QwPixelImage *dst, const QwPixelAffine *affine,
    const QwPixelSampleOptions *options);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_PIXEL_PIXEL_H */
