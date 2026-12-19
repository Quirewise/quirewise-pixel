/* quirewise-pixel: affine sampling tests.
 *
 * Hand-computed expected byte vectors are documented in the accompanying
 * test vectors.  Covers nearest/bilinear/area, rotation,
 * shear, up/downscaling, transparent and clamped edges, premultiplied
 * filtering (no black/white fringes), banding consistency, budgets,
 * cancellation and error codes.  Public header only. */

#include "test_support.h"

#include <math.h>

static const QwPixelAffine M_IDENTITY = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
static const QwPixelAffine M_UP2 = {0.5, 0.0, 0.0, 0.0, 0.5, 0.0};
static const QwPixelAffine M_ROT90 = {0.0, 1.0, 0.0, -1.0, 0.0, 2.0};
static const QwPixelAffine M_SHEAR = {1.0, 0.5, 0.0, 0.0, 1.0, 0.0};
static const QwPixelAffine M_DOWN2 = {2.0, 0.0, 0.0, 0.0, 2.0, 0.0};
static const QwPixelAffine M_X2 = {2.0, 0.0, 0.0, 0.0, 1.0, 0.0};
static const QwPixelAffine M_X15 = {1.5, 0.0, 0.0, 0.0, 1.0, 0.0};
static const QwPixelAffine M_X05 = {0.5, 0.0, 0.0, 0.0, 1.0, 0.0};
static const QwPixelAffine M_TRANSLATE_X1 = {1.0, 0.0, 1.0, 0.0, 1.0, 0.0};

static QwPixelImage run_sample(const QwPixelImage *src, uint32_t dw,
                               uint32_t dh, QwPixelFormat dfmt, size_t dstride,
                               const QwPixelAffine *m, QwPixelSampleMode mode,
                               QwPixelEdgeMode edge) {
    QwPixelImage dst;
    QwPixelSampleOptions options;
    memset(&dst, 0, sizeof(dst));
    if (qwpixel_image_alloc(&dst, dw, dh, dfmt, dstride) != QW_PIXEL_OK) {
        fprintf(stderr, "run_sample: allocation failed\n");
        exit(2);
    }
    memset(dst.pixels, 0x5A, dst.size);
    qwpixel_sample_options_init(&options);
    options.mode = mode;
    options.edge = edge;
    CHECK_STATUS(qwpixel_sample_affine(src, &dst, m, &options), QW_PIXEL_OK);
    return dst;
}

static const uint8_t SQ_RGBA[16] = {
    255, 0,   0,   255, 0,   255, 0,   255,
    0,   0,   255, 255, 255, 255, 255, 255,
};

static QwPixelImage make_square_rgba(void) {
    return test_make_image(2, 2, QW_PIXEL_RGBA32, 0, SQ_RGBA, 0);
}

static void test_identity_and_up2(void) {
    QwPixelImage src = make_square_rgba();
    const uint8_t up2_nearest[64] = {
        255, 0, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 255,
        0, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 0, 255,
        255, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0, 0,
        255, 255, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    };
    const uint8_t up2_bilinear[64] = {
        255, 0, 0, 255, 191, 64, 0, 255, 64, 191, 0, 255, 0, 255, 0, 255, 191,
        0, 64, 255, 159, 64, 64, 255, 96, 191, 64, 255, 64, 255, 64, 255, 64,
        0, 191, 255, 96, 64, 191, 255, 159, 191, 191, 255, 191, 255, 191, 255,
        0, 0, 255, 255, 64, 64, 255, 255, 191, 191, 255, 255, 255, 255, 255,
        255,
    };
    const uint8_t up2_area[64] = {
        255, 0, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 255,
        0, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 0, 255,
        255, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0, 0,
        255, 255, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    };
    QwPixelImage dst;
    int mode;
    for (mode = 0; mode < 3; ++mode) {
        QwPixelSampleMode m = mode == 0   ? QW_PIXEL_SAMPLE_NEAREST
                              : mode == 1 ? QW_PIXEL_SAMPLE_BILINEAR
                                          : QW_PIXEL_SAMPLE_AREA;
        dst = run_sample(&src, 2, 2, QW_PIXEL_RGBA32, 0, &M_IDENTITY, m,
                         QW_PIXEL_EDGE_CLAMP);
        CHECK_IMAGE(dst, SQ_RGBA, "identity 2x2 RGBA32 (all modes)");
        qwpixel_image_release(&dst);
    }
    dst = run_sample(&src, 4, 4, QW_PIXEL_RGBA32, 0, &M_UP2,
                     QW_PIXEL_SAMPLE_NEAREST, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, up2_nearest, "2x upscale nearest");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 4, 4, QW_PIXEL_RGBA32, 0, &M_UP2,
                     QW_PIXEL_SAMPLE_BILINEAR, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, up2_bilinear, "2x upscale bilinear hand table");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 4, 4, QW_PIXEL_RGBA32, 0, &M_UP2,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, up2_area, "2x upscale area (block replication)");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);
}

static void test_rot90_and_shear(void) {
    const uint8_t rot90_out[16] = {
        0,   0,   255, 255, 255, 0,   0,   255,
        255, 255, 255, 255, 0,   255, 0,   255,
    };
    const uint8_t shear_transparent[16] = {
        191, 64,  0,   255, 0,   255, 0,   255,
        191, 191, 255, 255, 0,   0,   0,   0,
    };
    const uint8_t shear_clamp[16] = {
        191, 64,  0,   255, 0,   255, 0,   255,
        191, 191, 255, 255, 255, 255, 255, 255,
    };
    const uint8_t shear_nearest_transparent[16] = {
        255, 0,   0,   255, 0,   255, 0,   255,
        255, 255, 255, 255, 0,   0,   0,   0,
    };
    const uint8_t shear_nearest_clamp[16] = {
        255, 0,   0,   255, 0,   255, 0,   255,
        255, 255, 255, 255, 255, 255, 255, 255,
    };
    QwPixelImage src = make_square_rgba();
    QwPixelImage dst;
    int mode;
    for (mode = 0; mode < 3; ++mode) {
        QwPixelSampleMode m = mode == 0   ? QW_PIXEL_SAMPLE_NEAREST
                              : mode == 1 ? QW_PIXEL_SAMPLE_BILINEAR
                                          : QW_PIXEL_SAMPLE_AREA;
        dst = run_sample(&src, 2, 2, QW_PIXEL_RGBA32, 0, &M_ROT90, m,
                         QW_PIXEL_EDGE_TRANSPARENT);
        CHECK_IMAGE(dst, rot90_out, "90-degree clockwise rotation");
        qwpixel_image_release(&dst);
    }
    dst = run_sample(&src, 2, 2, QW_PIXEL_RGBA32, 0, &M_SHEAR,
                     QW_PIXEL_SAMPLE_BILINEAR, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, shear_transparent, "shear bilinear transparent edge");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 2, 2, QW_PIXEL_RGBA32, 0, &M_SHEAR,
                     QW_PIXEL_SAMPLE_BILINEAR, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, shear_clamp, "shear bilinear clamp edge");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 2, 2, QW_PIXEL_RGBA32, 0, &M_SHEAR,
                     QW_PIXEL_SAMPLE_NEAREST, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, shear_nearest_transparent, "shear nearest transparent");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 2, 2, QW_PIXEL_RGBA32, 0, &M_SHEAR,
                     QW_PIXEL_SAMPLE_NEAREST, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, shear_nearest_clamp, "shear nearest clamp");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);
}

static void test_area_downscale(void) {
    const uint8_t alpha_sq[16] = {
        255, 0,   0,   255, 0,   255, 0,   0,
        0,   0,   255, 0,   255, 255, 255, 255,
    };
    const uint8_t down2_alpha[4] = {255, 128, 128, 128};
    const uint8_t bw_sq[16] = {
        0,   0,   0,   255, 255, 255, 255, 255,
        255, 255, 255, 255, 0,   0,   0,   255,
    };
    const uint8_t down2_bw[4] = {128, 128, 128, 255};
    const uint8_t rgb4[12] = {10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120};
    const uint8_t down4to2[6] = {25, 35, 45, 85, 95, 105};
    const uint8_t gray3[3] = {0, 100, 200};
    const uint8_t down3to2[2] = {33, 167};
    QwPixelImage src;
    QwPixelImage dst;

    src = test_make_image(2, 2, QW_PIXEL_RGBA32, 0, alpha_sq, 0);
    dst = run_sample(&src, 1, 1, QW_PIXEL_RGBA32, 0, &M_DOWN2,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, down2_alpha,
                "2x2 -> 1x1 area alpha weighting (no colour bleed)");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);

    src = test_make_image(2, 2, QW_PIXEL_RGBA32, 0, bw_sq, 0);
    dst = run_sample(&src, 1, 1, QW_PIXEL_RGBA32, 0, &M_DOWN2,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, down2_bw,
                "2x2 -> 1x1 area average 128 (box-filter aligned)");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);

    src = test_make_image(4, 1, QW_PIXEL_RGB24, 0, rgb4, 0);
    dst = run_sample(&src, 2, 1, QW_PIXEL_RGB24, 0, &M_X2,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, down4to2, "4x1 RGB -> 2x1 area");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);

    src = test_make_image(3, 1, QW_PIXEL_GRAY8, 0, gray3, 0);
    dst = run_sample(&src, 2, 1, QW_PIXEL_GRAY8, 0, &M_X15,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, down3to2, "3x1 GRAY -> 2x1 area (non-integer ratio)");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);
}

static void test_alpha_edges_and_premul(void) {
    const uint8_t alpha_row[8] = {200, 0, 0, 255, 200, 0, 0, 0};
    const uint8_t edge_up4[16] = {
        200, 0, 0, 255, 200, 0, 0, 191,
        200, 0, 0, 64,  0,   0, 0, 0,
    };
    const uint8_t trans_out[8] = {4, 5, 6, 255, 0, 0, 0, 0};
    const uint8_t clamp_out[8] = {4, 5, 6, 255, 4, 5, 6, 255};
    const uint8_t premul_sq[16] = {
        255, 0,   0,   255, 0, 0, 0, 0,
        0,   0,   0,   0,   255, 255, 255, 255,
    };
    const uint8_t premul_down_straight[4] = {255, 128, 128, 128};
    const uint8_t premul_down_premul[4] = {128, 64, 64, 128};
    QwPixelImage src;
    QwPixelImage dst;

    src = test_make_image(2, 1, QW_PIXEL_RGBA32, 0, alpha_row, 0);
    dst = run_sample(&src, 4, 1, QW_PIXEL_RGBA32, 0, &M_X05,
                     QW_PIXEL_SAMPLE_BILINEAR, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, edge_up4,
                "bilinear upscale alpha edge (premultiplied filter)");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);

    src = test_make_image(2, 1, QW_PIXEL_RGBA32, 0,
                          (const uint8_t[]){1, 2, 3, 255, 4, 5, 6, 255}, 0);
    dst = run_sample(&src, 2, 1, QW_PIXEL_RGBA32, 0, &M_TRANSLATE_X1,
                     QW_PIXEL_SAMPLE_NEAREST, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, trans_out, "translate nearest transparent");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 2, 1, QW_PIXEL_RGBA32, 0, &M_TRANSLATE_X1,
                     QW_PIXEL_SAMPLE_NEAREST, QW_PIXEL_EDGE_CLAMP);
    CHECK_IMAGE(dst, clamp_out, "translate nearest clamp");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);

    src = test_make_image(2, 2, QW_PIXEL_RGBA32_PREMUL, 0, premul_sq, 0);
    dst = run_sample(&src, 1, 1, QW_PIXEL_RGBA32, 0, &M_DOWN2,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, premul_down_straight,
                "premultiplied source area -> straight RGBA");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 1, 1, QW_PIXEL_RGBA32_PREMUL, 0, &M_DOWN2,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    CHECK_IMAGE(dst, premul_down_premul,
                "premultiplied source area -> premultiplied RGBA");
    qwpixel_image_release(&dst);
    qwpixel_image_release(&src);
}

/* Compare the pixels of part (at offset x0,y0) with the same rectangle of
 * full; both images must have the same format. */
static int compare_region(const QwPixelImage *full, const QwPixelImage *part,
                          uint32_t x0, uint32_t y0) {
    size_t ch = test_channels(full->format);
    uint32_t x;
    uint32_t y;
    for (y = 0; y < part->height; ++y) {
        for (x = 0; x < part->width; ++x) {
            const uint8_t *a = test_cpixel(full, x0 + x, y0 + y);
            const uint8_t *b = test_cpixel(part, x, y);
            if (memcmp(a, b, ch) != 0) {
                return 0;
            }
        }
    }
    return 1;
}

static void test_no_black_white_fringes(void) {
    const double c = 0.86602540378443864676;
    const double s = 0.5;
    QwPixelAffine rot = {c, s, 4.0 - 6.0 * c - 6.0 * s,
                         -s, c, 4.0 + 6.0 * s - 6.0 * c};
    QwPixelImage black_src;
    QwPixelImage white_src;
    QwPixelImage black_dst;
    QwPixelImage white_dst;
    QwPixelImage clamp_dst;
    uint32_t x;
    uint32_t y;
    int opaque = 0;
    int semi = 0;
    int transparent = 0;

    memset(&black_src, 0, sizeof(black_src));
    memset(&white_src, 0, sizeof(white_src));
    CHECK_STATUS(
        qwpixel_image_alloc(&black_src, 8, 8, QW_PIXEL_RGBA32, 0),
        QW_PIXEL_OK);
    CHECK_STATUS(
        qwpixel_image_alloc(&white_src, 8, 8, QW_PIXEL_RGBA32, 0),
        QW_PIXEL_OK);
    for (y = 0; y < 8; ++y) {
        for (x = 0; x < 8; ++x) {
            uint8_t *bp = test_pixel(&black_src, x, y);
            uint8_t *wp = test_pixel(&white_src, x, y);
            int center = x >= 2 && x <= 5 && y >= 2 && y <= 5;
            if (center) {
                bp[0] = wp[0] = 200;
                bp[1] = wp[1] = 30;
                bp[2] = wp[2] = 30;
                bp[3] = wp[3] = 255;
            } else {
                bp[0] = bp[1] = bp[2] = 0; /* transparent black */
                bp[3] = 0;
                wp[0] = wp[1] = wp[2] = 255; /* transparent white */
                wp[3] = 0;
            }
        }
    }
    black_dst = run_sample(&black_src, 12, 12, QW_PIXEL_RGBA32, 0, &rot,
                           QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    white_dst = run_sample(&white_src, 12, 12, QW_PIXEL_RGBA32, 0, &rot,
                           QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
    clamp_dst = run_sample(&black_src, 12, 12, QW_PIXEL_RGBA32, 0, &rot,
                           QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_CLAMP);
    /* Transparent black and transparent white backgrounds must produce the
     * same result: the RGB of fully transparent samples carries no weight. */
    CHECK_BYTES(black_dst.pixels, white_dst.pixels, black_dst.size,
                "transparent-black vs transparent-white rotation output");
    for (y = 0; y < 12; ++y) {
        for (x = 0; x < 12; ++x) {
            const uint8_t *p = test_cpixel(&black_dst, x, y);
            const uint8_t *q = test_cpixel(&clamp_dst, x, y);
            if (p[3] == 0) {
                ++transparent;
                CHECK_EQ(p[0], 0);
                CHECK_EQ(p[1], 0);
                CHECK_EQ(p[2], 0);
            } else {
                CHECK(abs((int)p[0] - 200) <= 1);
                CHECK(abs((int)p[1] - 30) <= 1);
                CHECK(abs((int)p[2] - 30) <= 1);
                if (p[3] == 255) {
                    ++opaque;
                    CHECK_EQ(p[0], 200);
                    CHECK_EQ(p[1], 30);
                    CHECK_EQ(p[2], 30);
                } else {
                    ++semi;
                }
            }
            if (q[3] > 0) {
                CHECK(abs((int)q[0] - 200) <= 1);
                CHECK(abs((int)q[1] - 30) <= 1);
                CHECK(abs((int)q[2] - 30) <= 1);
            } else {
                CHECK_EQ(q[0], 0);
                CHECK_EQ(q[1], 0);
                CHECK_EQ(q[2], 0);
            }
        }
    }
    CHECK(opaque > 0);
    CHECK(semi > 0);
    CHECK(transparent > 0);
    /* Corners lie outside the rotated square: fully transparent. */
    {
        const uint32_t xs[4] = {0, 11, 0, 11};
        const uint32_t ys[4] = {0, 0, 11, 11};
        int i;
        for (i = 0; i < 4; ++i) {
            CHECK_EQ(test_cpixel(&black_dst, xs[i], ys[i])[3], 0);
            CHECK_EQ(test_cpixel(&clamp_dst, xs[i], ys[i])[3], 0);
        }
    }
    qwpixel_image_release(&black_src);
    qwpixel_image_release(&white_src);
    qwpixel_image_release(&black_dst);
    qwpixel_image_release(&white_dst);
    qwpixel_image_release(&clamp_dst);
}

static void test_banding(void) {
    const double c = 0.86602540378443864676;
    const double s = 0.5;
    /* Rotation + minification around the source centre (dst 7x5 -> src 5x4). */
    QwPixelAffine m = {0.7 * c, 0.7 * s, 2.5 - 3.5 * 0.7 * c - 2.5 * 0.7 * s,
                       -0.7 * s, 0.7 * c, 2.0 + 3.5 * 0.7 * s - 2.5 * 0.7 * c};
    QwPixelImage src;
    QwPixelImage full;
    QwPixelImage band;
    QwPixelAffine bm;
    uint32_t x;
    uint32_t y;
    int modes[2] = {QW_PIXEL_SAMPLE_AREA, QW_PIXEL_SAMPLE_BILINEAR};
    int mi;
    memset(&src, 0, sizeof(src));
    CHECK_STATUS(qwpixel_image_alloc(&src, 5, 4, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    for (y = 0; y < 4; ++y) {
        for (x = 0; x < 5; ++x) {
            uint8_t *p = test_pixel(&src, x, y);
            p[0] = (uint8_t)(20 + 40 * x);
            p[1] = (uint8_t)(30 + 50 * y);
            p[2] = (uint8_t)(200 - 20 * x - 10 * y);
            p[3] = (uint8_t)(40 + 50 * x + 10 * y);
        }
    }
    for (mi = 0; mi < 2; ++mi) {
        QwPixelSampleMode mode = (QwPixelSampleMode)modes[mi];
        full = run_sample(&src, 7, 5, QW_PIXEL_RGBA32, 0, &m, mode,
                          QW_PIXEL_EDGE_TRANSPARENT);
        /* Horizontal bands: rows 0..1, 2..3, 4..4. */
        {
            const uint32_t starts[3] = {0, 2, 4};
            const uint32_t heights[3] = {2, 2, 1};
            int b;
            for (b = 0; b < 3; ++b) {
                bm = m;
                bm.m02 = m.m02 + m.m01 * (double)starts[b];
                bm.m12 = m.m12 + m.m11 * (double)starts[b];
                band = run_sample(&src, 7, heights[b], QW_PIXEL_RGBA32, 0,
                                  &bm, mode, QW_PIXEL_EDGE_TRANSPARENT);
                CHECK(compare_region(&full, &band, 0, starts[b]));
                qwpixel_image_release(&band);
            }
        }
        /* Vertical bands: columns 0..2, 3..4, 5..6. */
        {
            const uint32_t starts[3] = {0, 3, 5};
            const uint32_t widths[3] = {3, 2, 2};
            int b;
            for (b = 0; b < 3; ++b) {
                bm = m;
                bm.m02 = m.m02 + m.m00 * (double)starts[b];
                bm.m12 = m.m12 + m.m10 * (double)starts[b];
                band = run_sample(&src, widths[b], 5, QW_PIXEL_RGBA32, 0,
                                  &bm, mode, QW_PIXEL_EDGE_TRANSPARENT);
                CHECK(compare_region(&full, &band, starts[b], 0));
                qwpixel_image_release(&band);
            }
        }
        qwpixel_image_release(&full);
    }
    /* Axis-aligned area bands on a 4x4 -> 2x2 downscale. */
    {
        QwPixelAffine down = {2.0, 0.0, 0.0, 0.0, 2.0, 0.0};
        QwPixelImage s2;
        QwPixelImage f2;
        QwPixelImage half;
        QwPixelAffine hm;
        memset(&s2, 0, sizeof(s2));
        CHECK_STATUS(qwpixel_image_alloc(&s2, 4, 4, QW_PIXEL_RGBA32, 0),
                     QW_PIXEL_OK);
        for (y = 0; y < 4; ++y) {
            for (x = 0; x < 4; ++x) {
                uint8_t *p = test_pixel(&s2, x, y);
                p[0] = (uint8_t)(x * 60);
                p[1] = (uint8_t)(y * 60);
                p[2] = (uint8_t)(x * 10 + y * 20);
                p[3] = (uint8_t)(100 + x * 20 + y * 30);
            }
        }
        f2 = run_sample(&s2, 2, 2, QW_PIXEL_RGBA32, 0, &down,
                        QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
        hm = down;
        hm.m12 = 2.0 * 1.0;
        half = run_sample(&s2, 2, 1, QW_PIXEL_RGBA32, 0, &hm,
                          QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_TRANSPARENT);
        CHECK(compare_region(&f2, &half, 0, 1));
        qwpixel_image_release(&half);
        qwpixel_image_release(&f2);
        qwpixel_image_release(&s2);
    }
    qwpixel_image_release(&src);
}

static int cancel_after(void *context) {
    int *state = (int *)context;
    ++state[0];
    return state[0] >= state[1];
}

static void test_budget_cancel_errors(void) {
    QwPixelImage src;
    QwPixelImage dst;
    QwPixelSampleOptions options;
    QwPixelAffine bad_matrix;
    uint8_t *guard;
    int state[2];

    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&src, 2, 2, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    memcpy(src.pixels, SQ_RGBA, 16u);
    CHECK_STATUS(qwpixel_image_alloc(&dst, 64, 64, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    guard = (uint8_t *)malloc(dst.size);
    CHECK(guard != NULL);
    memset(dst.pixels, 0xCC, dst.size);
    memcpy(guard, dst.pixels, dst.size);

    /* Budget overruns are detected before any write. */
    qwpixel_sample_options_init(&options);
    options.mode = QW_PIXEL_SAMPLE_NEAREST;
    options.max_pixels = 1000;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &options),
                 QW_PIXEL_ERR_RESOURCE_LIMIT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "budget (pixels) leaves dst");
    options.max_pixels = 4096;
    options.max_bytes = 16383;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &options),
                 QW_PIXEL_ERR_RESOURCE_LIMIT);
    CHECK_BYTES(dst.pixels, guard, dst.size, "budget (bytes) leaves dst");
    options.max_bytes = 16384;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &options),
                 QW_PIXEL_OK);
    qwpixel_image_release(&dst);

    /* Immediate cancellation writes nothing. */
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 4, 4, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0xCC, dst.size);
    free(guard);
    guard = (uint8_t *)malloc(dst.size);
    CHECK(guard != NULL);
    memcpy(guard, dst.pixels, dst.size);
    qwpixel_sample_options_init(&options);
    options.mode = QW_PIXEL_SAMPLE_NEAREST;
    state[0] = 0;
    state[1] = 1;
    options.cancel = cancel_after;
    options.cancel_context = state;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_UP2, &options),
                 QW_PIXEL_ERR_CANCELLED);
    CHECK_BYTES(dst.pixels, guard, dst.size, "immediate cancel leaves dst");
    CHECK_EQ(state[0], 1);

    /* Cancellation observed before row 1: row 0 is written, rows 1.. stay. */
    state[0] = 0;
    state[1] = 2;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_UP2, &options),
                 QW_PIXEL_ERR_CANCELLED);
    CHECK_EQ(state[0], 2);
    {
        uint32_t x;
        for (x = 0; x < 4; ++x) {
            const uint8_t *p = test_cpixel(&dst, x, 0);
            CHECK(p[3] != 0xCC || p[0] != 0xCC || p[1] != 0xCC);
        }
        for (x = 0; x < 4; ++x) {
            const uint8_t *p = test_cpixel(&dst, x, 1);
            CHECK_EQ(p[0], 0xCC);
            CHECK_EQ(p[3], 0xCC);
        }
    }
    qwpixel_image_release(&dst);

    /* Argument errors. */
    CHECK_STATUS(qwpixel_sample_affine(NULL, &dst, &M_IDENTITY, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_sample_affine(&src, NULL, &M_IDENTITY, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, NULL, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    memset(&bad_matrix, 0, sizeof(bad_matrix));
    bad_matrix.m00 = 1.0;
    bad_matrix.m11 = 1.0;
    bad_matrix.m02 = NAN;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &bad_matrix, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    bad_matrix.m02 = INFINITY;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &bad_matrix, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, NULL),
                 QW_PIXEL_ERR_INVALID_ARGUMENT); /* dst is zeroed */

    /* Invalid option values. */
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    qwpixel_sample_options_init(&options);
    options.mode = (QwPixelSampleMode)9;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &options),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_sample_options_init(&options);
    options.edge = (QwPixelEdgeMode)9;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &options),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    qwpixel_sample_options_init(&options);
    options.struct_size = 7;
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &options),
                 QW_PIXEL_ERR_INVALID_ARGUMENT);
    /* A zeroed options struct selects AREA + CLAMP. */
    {
        QwPixelSampleOptions zeroed;
        memset(&zeroed, 0, sizeof(zeroed));
        CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, &zeroed),
                     QW_PIXEL_OK);
        CHECK_IMAGE(dst, SQ_RGBA, "zeroed sample options = AREA identity");
    }
    qwpixel_image_release(&dst);

    /* Alpha source -> non-alpha destination is rejected. */
    memset(&dst, 0, sizeof(dst));
    CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGB24, 0),
                 QW_PIXEL_OK);
    memset(dst.pixels, 0xCC, dst.size);
    free(guard);
    guard = (uint8_t *)malloc(dst.size);
    CHECK(guard != NULL);
    memcpy(guard, dst.pixels, dst.size);
    CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &M_IDENTITY, NULL),
                 QW_PIXEL_ERR_UNSUPPORTED);
    CHECK_BYTES(dst.pixels, guard, dst.size, "alpha drop rejected untouched");
    qwpixel_image_release(&dst);

    /* Degenerate (zero) footprint: zero output, no crash. */
    {
        QwPixelAffine zero = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        memset(&dst, 0, sizeof(dst));
        CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGBA32, 0),
                     QW_PIXEL_OK);
        memset(dst.pixels, 0x5A, dst.size);
        CHECK_STATUS(qwpixel_sample_affine(&src, &dst, &zero, NULL),
                     QW_PIXEL_OK);
        {
            size_t i;
            for (i = 0; i < dst.size; ++i) {
                CHECK_EQ(dst.pixels[i], 0);
            }
        }
        qwpixel_image_release(&dst);
    }
    /* Very large finite matrices must not crash or write out of bounds. */
    {
        QwPixelAffine huge = {1e18, 0.0, 0.0, 0.0, 1e18, 0.0};
        QwPixelAffine astronomical = {1e300, 0.0, 0.0, 0.0, 1e300, 0.0};
        int which;
        for (which = 0; which < 2; ++which) {
            QwPixelAffine *m = which == 0 ? &huge : &astronomical;
            memset(&dst, 0, sizeof(dst));
            CHECK_STATUS(qwpixel_image_alloc(&dst, 2, 2, QW_PIXEL_RGBA32, 0),
                         QW_PIXEL_OK);
            memset(dst.pixels, 0x5A, dst.size);
            CHECK_STATUS(qwpixel_sample_affine(&src, &dst, m, NULL),
                         QW_PIXEL_OK);
            qwpixel_image_release(&dst);
        }
    }
    /* Overlap between source and destination. */
    {
        QwPixelImage alias = src;
        CHECK_STATUS(qwpixel_sample_affine(&src, &alias, &M_IDENTITY, NULL),
                     QW_PIXEL_ERR_INVALID_ARGUMENT);
    }
    free(guard);
    qwpixel_image_release(&src);
}

static void test_premul_identity(void) {
    const uint8_t premul_in[16] = {
        255, 0,  0, 255, 100, 50, 25, 128,
        50,  25, 12, 100, 0,   0,  0,  0,
    };
    QwPixelImage src;
    QwPixelImage expected;
    QwPixelImage dst;
    memset(&src, 0, sizeof(src));
    memset(&expected, 0, sizeof(expected));
    memset(&dst, 0, sizeof(dst));
    src = test_make_image(4, 1, QW_PIXEL_RGBA32_PREMUL, 20, premul_in, 0xA5);
    CHECK_STATUS(qwpixel_image_alloc(&expected, 4, 1, QW_PIXEL_RGBA32, 0),
                 QW_PIXEL_OK);
    CHECK_STATUS(qwpixel_unpremultiply(&src, &expected), QW_PIXEL_OK);
    dst = run_sample(&src, 4, 1, QW_PIXEL_RGBA32, 0, &M_IDENTITY,
                     QW_PIXEL_SAMPLE_NEAREST, QW_PIXEL_EDGE_CLAMP);
    CHECK_BYTES(dst.pixels, expected.pixels, expected.size,
                "nearest identity premul -> straight equals unpremultiply");
    qwpixel_image_release(&dst);
    dst = run_sample(&src, 4, 1, QW_PIXEL_RGBA32, 0, &M_IDENTITY,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_CLAMP);
    CHECK_BYTES(dst.pixels, expected.pixels, expected.size,
                "area identity premul -> straight equals unpremultiply");
    qwpixel_image_release(&dst);
    /* Premultiplied identity stays byte-exact in premultiplied output. */
    dst = run_sample(&src, 4, 1, QW_PIXEL_RGBA32_PREMUL, 0, &M_IDENTITY,
                     QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_CLAMP);
    CHECK_BYTES(dst.pixels, premul_in, sizeof(premul_in),
                "area identity premul -> premul exact");
    qwpixel_image_release(&dst);
    /* Straight identity -> premultiplied equals qwpixel_premultiply. */
    {
        const uint8_t straight_in[16] = {
            255, 0,  0, 255, 200, 100, 50, 128,
            50,  25, 12, 100, 0,   0,   0,  0,
        };
        QwPixelImage s2 = test_make_image(4, 1, QW_PIXEL_RGBA32, 0,
                                          straight_in, 0);
        QwPixelImage p2;
        memset(&p2, 0, sizeof(p2));
        CHECK_STATUS(qwpixel_image_alloc(&p2, 4, 1, QW_PIXEL_RGBA32_PREMUL, 0),
                     QW_PIXEL_OK);
        CHECK_STATUS(qwpixel_premultiply(&s2, &p2), QW_PIXEL_OK);
        dst = run_sample(&s2, 4, 1, QW_PIXEL_RGBA32_PREMUL, 0, &M_IDENTITY,
                         QW_PIXEL_SAMPLE_AREA, QW_PIXEL_EDGE_CLAMP);
        CHECK_BYTES(dst.pixels, p2.pixels, p2.size,
                    "area identity straight -> premul equals premultiply");
        qwpixel_image_release(&dst);
        qwpixel_image_release(&p2);
        qwpixel_image_release(&s2);
    }
    qwpixel_image_release(&src);
    qwpixel_image_release(&expected);
}

int main(void) {
    test_identity_and_up2();
    test_rot90_and_shear();
    test_area_downscale();
    test_alpha_edges_and_premul();
    test_no_black_white_fringes();
    test_banding();
    test_budget_cancel_errors();
    test_premul_identity();
    return test_finish("quirewise_pixel_sample_test");
}
