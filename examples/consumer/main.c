/* Quirewise Pixel direct-call example and installed-package consumer.
 *
 * This file includes only the public header <quirewise/pixel/pixel.h>.  It is
 * built in-tree by the top-level project and, after installation, as a
 * standalone consumer through find_package(QuirewisePixel CONFIG REQUIRED).
 * It exercises allocation/release, conversion, premultiplied alpha, affine
 * sampling, cropping, compositing and planar pack/unpack. */

#include "quirewise/pixel/pixel.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t fnv1a(const uint8_t *data, size_t size) {
    uint32_t hash = 2166136261u;
    size_t i;
    for (i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

static int fail(const char *what, QwPixelStatus status) {
    fprintf(stderr, "%s failed: %d (%s)\n", what, (int)status,
            qwpixel_status_name(status));
    return 1;
}

int main(void) {
    QwPixelImage rgba;
    QwPixelImage premul;
    QwPixelImage straight;
    QwPixelImage source;
    QwPixelImage scaled;
    QwPixelImage cropped;
    QwPixelImage background;
    QwPixelImage packed;
    QwPixelPlane planes[4];
    QwPixelAffine up2 = {0.5, 0.0, 0.0, 0.0, 0.5, 0.0};
    QwPixelSampleOptions sample_options;
    QwPixelCompositeOptions composite_options;
    QwPixelStatus status;
    uint32_t x;
    uint32_t y;
    int rc = 0;

    printf("quirewise-pixel %s abi=%u\n", qwpixel_version_string(),
           (unsigned)qwpixel_abi_version());

    /* 1. Allocate a 4x2 straight RGBA image; pixel (0,0) is fully transparent
     *    with a non-zero RGB value, the rest is semi-transparent. */
    status = qwpixel_image_alloc(&rgba, 4, 2, QW_PIXEL_RGBA32, 0);
    if (status != QW_PIXEL_OK) {
        return fail("alloc rgba", status);
    }
    for (y = 0; y < rgba.height; ++y) {
        for (x = 0; x < rgba.width; ++x) {
            uint8_t *p = rgba.pixels + (size_t)y * rgba.stride + (size_t)x * 4u;
            p[0] = (uint8_t)(40u * x + 20u);
            p[1] = (uint8_t)(60u * y + 40u);
            p[2] = (uint8_t)(220u - 30u * x);
            p[3] = (x == 0u && y == 0u) ? 0u : 96u;
        }
    }
    printf("rgba: 4x2 stride=%zu pixels-hash=%08x\n", rgba.stride,
           (unsigned)fnv1a(rgba.pixels, rgba.size));

    /* 2. Premultiply, then unpremultiply back. */
    status = qwpixel_image_alloc(&premul, 4, 2, QW_PIXEL_RGBA32_PREMUL, 0);
    if (status != QW_PIXEL_OK) {
        return fail("alloc premul", status);
    }
    status = qwpixel_convert(&rgba, &premul);
    if (status != QW_PIXEL_OK) {
        qwpixel_image_release(&rgba);
        qwpixel_image_release(&premul);
        return fail("convert to premul", status);
    }
    status = qwpixel_image_alloc(&straight, 4, 2, QW_PIXEL_RGBA32, 0);
    if (status != QW_PIXEL_OK) {
        qwpixel_image_release(&rgba);
        qwpixel_image_release(&premul);
        return fail("alloc straight", status);
    }
    status = qwpixel_unpremultiply(&premul, &straight);
    if (status != QW_PIXEL_OK) {
        qwpixel_image_release(&rgba);
        qwpixel_image_release(&premul);
        qwpixel_image_release(&straight);
        return fail("unpremultiply", status);
    }
    printf("premul: hash=%08x; unpremul: hash=%08x\n",
           (unsigned)fnv1a(premul.pixels, premul.size),
           (unsigned)fnv1a(straight.pixels, straight.size));

    /* 3. 2x bilinear upscale to 8x4 and a 2x2 crop. */
    qwpixel_sample_options_init(&sample_options);
    sample_options.mode = QW_PIXEL_SAMPLE_BILINEAR;
    sample_options.edge = QW_PIXEL_EDGE_CLAMP;
    status = qwpixel_image_alloc(&scaled, 8, 4, QW_PIXEL_RGBA32, 0);
    if (status != QW_PIXEL_OK) {
        rc = fail("alloc scaled", status);
        goto cleanup;
    }
    status = qwpixel_sample_affine(&rgba, &scaled, &up2, &sample_options);
    if (status != QW_PIXEL_OK) {
        rc = fail("sample affine", status);
        goto cleanup;
    }
    printf("scaled: 8x4 bilinear hash=%08x\n",
           (unsigned)fnv1a(scaled.pixels, scaled.size));

    status = qwpixel_image_alloc(&cropped, 2, 2, QW_PIXEL_RGBA32, 0);
    if (status != QW_PIXEL_OK) {
        rc = fail("alloc cropped", status);
        goto cleanup;
    }
    status = qwpixel_crop(&scaled, &cropped, 3, 1, 2, 2);
    if (status != QW_PIXEL_OK) {
        rc = fail("crop", status);
        goto cleanup;
    }
    printf("cropped: 2x2 hash=%08x\n",
           (unsigned)fnv1a(cropped.pixels, cropped.size));

    /* 4. Composite the semi-transparent crop onto an opaque RGB background. */
    status = qwpixel_image_alloc(&background, 2, 2, QW_PIXEL_RGB24, 0);
    if (status != QW_PIXEL_OK) {
        rc = fail("alloc background", status);
        goto cleanup;
    }
    memset(background.pixels, 255, background.size);
    qwpixel_composite_options_init(&composite_options);
    composite_options.opacity = 200u;
    status = qwpixel_composite(&background, &cropped, 0, 0,
                               &composite_options);
    if (status != QW_PIXEL_OK) {
        rc = fail("composite", status);
        goto cleanup;
    }
    printf("composited: 2x2 RGB over white hash=%08x\n",
           (unsigned)fnv1a(background.pixels, background.size));

    /* 5. Unpack to planes and pack back into a new image. */
    status = qwpixel_image_alloc(&source, 4, 2, QW_PIXEL_RGBA32, 0);
    if (status != QW_PIXEL_OK) {
        rc = fail("alloc source", status);
        goto cleanup;
    }
    memcpy(source.pixels, rgba.pixels, rgba.size);
    for (x = 0; x < 4u; ++x) {
        planes[x].data = (uint8_t *)malloc((size_t)source.width *
                                           (size_t)source.height);
        if (planes[x].data == NULL) {
            rc = 1;
            goto cleanup;
        }
        planes[x].stride = source.width;
        planes[x].size = (size_t)source.width * source.height;
    }
    status = qwpixel_unpack(&source, planes, 4);
    if (status != QW_PIXEL_OK) {
        rc = fail("unpack", status);
        goto cleanup_planes;
    }
    status = qwpixel_image_alloc(&packed, 4, 2, QW_PIXEL_RGBA32, 0);
    if (status != QW_PIXEL_OK) {
        rc = fail("alloc packed", status);
        goto cleanup_planes;
    }
    status = qwpixel_pack(planes, 4, &packed);
    if (status != QW_PIXEL_OK) {
        rc = fail("pack", status);
        goto cleanup_planes;
    }
    if (memcmp(packed.pixels, source.pixels, source.size) != 0) {
        fprintf(stderr, "pack/unpack round trip mismatch\n");
        rc = 1;
    } else {
        printf("pack/unpack: round trip ok\n");
    }
    qwpixel_image_release(&packed);

cleanup_planes:
    for (x = 0; x < 4u; ++x) {
        free(planes[x].data);
    }
cleanup:
    qwpixel_image_release(&rgba);
    qwpixel_image_release(&premul);
    qwpixel_image_release(&straight);
    qwpixel_image_release(&scaled);
    qwpixel_image_release(&cropped);
    qwpixel_image_release(&background);
    qwpixel_image_release(&source);
    if (rc == 0) {
        printf("consumer: ok\n");
    }
    return rc;
}
