#ifndef QUIREWISE_PIXEL_INTERNAL_H
#define QUIREWISE_PIXEL_INTERNAL_H

/* Private helpers shared by the quirewise-pixel implementation units.
 * This header is not installed and is not part of the public API. */

#include "quirewise/pixel/pixel.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Layout validation shared by image_is_valid and every operation.  Returns 1
 * when the structural contract in pixel.h holds, 0 otherwise. */
int qw_pixel_image_ok(const QwPixelImage *image);

/* 1 when the two byte ranges overlap; either size may be zero.  Uses pointer
 * ordering arithmetic that cannot overflow for valid objects. */
int qw_pixel_overlap(const void *a, size_t a_size, const void *b, size_t b_size);

/* 1 when every matrix entry is finite (NaN and +/-Inf are rejected). */
int qw_pixel_matrix_finite(const QwPixelAffine *m);

/* Integer helpers implementing the documented round-half-up rules. */
uint8_t qw_pixel_premul_byte(uint32_t c, uint32_t a);   /* (c*a+127)/255 */
uint8_t qw_pixel_unpremul_byte(uint32_t p, uint32_t a); /* A==0 ? 0 : min(255,(p*255+A/2)/A) */
uint32_t qw_pixel_luma(uint32_t r, uint32_t g, uint32_t b); /* (77r+150g+29b+128)>>8 */
uint8_t qw_pixel_round_byte(double v); /* round-half-up of a 0..255 scaled value */

/* Number of channels, or 0 for an unknown format. */
uint32_t qw_pixel_channels(QwPixelFormat format);
/* 1 when the format carries an alpha channel. */
int qw_pixel_has_alpha(QwPixelFormat format);

/* Convert one pixel from src format to dst format using the exact integer
 * rules.  The caller guarantees that the pair is supported by qwpixel_convert
 * (in particular, that alpha is not dropped). */
void qw_pixel_convert_pixel(const uint8_t *src_px, QwPixelFormat src_format,
                            uint8_t *dst_px, QwPixelFormat dst_format);

/* Zero the padding bytes of one destination row.  active is the number of
 * active bytes (width * channels); stride is the full row stride. */
void qw_pixel_zero_padding(uint8_t *row, size_t active, size_t stride);

/* Effective budgets: zero fields select the documented defaults; max_bytes
 * defaults to 4 * effective max_pixels without overflowing. */
size_t qw_pixel_effective_max_pixels(size_t requested);
size_t qw_pixel_effective_max_bytes(size_t requested, size_t max_pixels);

#endif /* QUIREWISE_PIXEL_INTERNAL_H */
