/* quirewise-pixel: deterministic randomized smoke test with guard canaries.
 *
 * Exercises every public operation on small random images with random
 * strides, formats, matrices, offsets, opacity and cancellation callbacks.
 * Guard bytes before and after every buffer detect out-of-bounds writes;
 * every successful output must have zeroed row padding and satisfy the
 * documented invariants.  Public header only. */

#include "test_support.h"

#define QW_GUARD 32u

static uint32_t g_rng = 0x9E3779B9u;

static uint32_t rng_next(void) {
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

static uint32_t rng_range(uint32_t limit) {
    return limit == 0u ? 0u : rng_next() % limit;
}

static uint8_t *guard_new(size_t size) {
    uint8_t *base = (uint8_t *)malloc(size + 2u * QW_GUARD);
    if (base == NULL) {
        fprintf(stderr, "guard_new: out of memory\n");
        exit(2);
    }
    memset(base, 0xA5, QW_GUARD);
    memset(base + QW_GUARD + size, 0x5A, QW_GUARD);
    return base + QW_GUARD;
}

static int guard_ok(const uint8_t *data, size_t size) {
    const uint8_t *base = data - QW_GUARD;
    size_t i;
    for (i = 0; i < QW_GUARD; ++i) {
        if (base[i] != 0xA5) {
            return 0;
        }
        if (base[QW_GUARD + size + i] != 0x5A) {
            return 0;
        }
    }
    return 1;
}

static void guard_free(uint8_t *data) {
    free(data - QW_GUARD);
}

static QwPixelFormat random_format(void) {
    static const QwPixelFormat formats[4] = {
        QW_PIXEL_GRAY8, QW_PIXEL_RGB24, QW_PIXEL_RGBA32,
        QW_PIXEL_RGBA32_PREMUL,
    };
    return formats[rng_range(4u)];
}

static void randomize_pixels(QwPixelImage *image) {
    size_t ch = test_channels(image->format);
    uint32_t x;
    uint32_t y;
    size_t i;
    for (i = 0; i < image->size; ++i) {
        image->pixels[i] = (uint8_t)rng_next();
    }
    if (image->format == QW_PIXEL_RGBA32_PREMUL) {
        /* Canonical premultiplied pixels: RGB bytes <= alpha. */
        for (y = 0; y < image->height; ++y) {
            for (x = 0; x < image->width; ++x) {
                uint8_t *p = image->pixels + y * image->stride + x * ch;
                uint8_t a = (uint8_t)rng_next();
                p[0] = (uint8_t)rng_range((uint32_t)a + 1u);
                p[1] = (uint8_t)rng_range((uint32_t)a + 1u);
                p[2] = (uint8_t)rng_range((uint32_t)a + 1u);
                p[3] = a;
            }
        }
    }
}

static int random_image(QwPixelImage *image) {
    uint32_t w = 1u + rng_range(8u);
    uint32_t h = 1u + rng_range(8u);
    QwPixelFormat fmt = random_format();
    size_t tight = (size_t)w * test_channels(fmt);
    size_t stride = tight + rng_range(9u);
    size_t size = stride * (size_t)h;
    memset(image, 0, sizeof(*image));
    image->pixels = guard_new(size);
    image->size = size;
    image->stride = stride;
    image->width = w;
    image->height = h;
    image->format = fmt;
    randomize_pixels(image);
    return 0;
}

static void random_free(QwPixelImage *image) {
    if (image->pixels != NULL) {
        guard_free(image->pixels);
        memset(image, 0, sizeof(*image));
    }
}

static int guards_ok_image(const QwPixelImage *image) {
    return guard_ok(image->pixels, image->size);
}

static void fuzz_convert_premul(void) {
    int iter;
    for (iter = 0; iter < 120; ++iter) {
        QwPixelImage src;
        QwPixelImage dst;
        size_t tight;
        size_t stride;
        QwPixelStatus status;
        uint32_t w;
        uint32_t h;
        random_image(&src);
        w = src.width;
        h = src.height;
        /* Destination: same dimensions, random format and stride. */
        {
            QwPixelFormat dfmt = random_format();
            tight = (size_t)w * test_channels(dfmt);
            stride = tight + rng_range(9u);
            memset(&dst, 0, sizeof(dst));
            dst.pixels = guard_new(stride * (size_t)h);
            dst.size = stride * (size_t)h;
            dst.stride = stride;
            dst.width = w;
            dst.height = h;
            dst.format = dfmt;
            memset(dst.pixels, 0xEE, dst.size);
        }
        status = qwpixel_convert(&src, &dst);
        if (qwpixel_format_has_alpha(src.format) &&
            !qwpixel_format_has_alpha(dst.format)) {
            int src_opaque = 1;
            size_t sch = test_channels(src.format);
            uint32_t px;
            uint32_t py;
            for (py = 0; py < src.height && src_opaque; ++py) {
                for (px = 0; px < src.width; ++px) {
                    if (src.pixels[py * src.stride + px * sch + 3u] != 255u) {
                        src_opaque = 0;
                        break;
                    }
                }
            }
            if (!src_opaque) {
            CHECK(status == QW_PIXEL_ERR_UNSUPPORTED);
            {
                size_t i;
                for (i = 0; i < dst.size; ++i) {
                    if (dst.pixels[i] != 0xEE) {
                        CHECK(0);
                        break;
                    }
                }
            }
            } else {
                CHECK(status == QW_PIXEL_OK);
                CHECK(test_padding_is_zero(&dst));
            }
        } else {
            CHECK(status == QW_PIXEL_OK);
            CHECK(test_padding_is_zero(&dst));
            /* Premultiplied output must satisfy p <= a. */
            if (dst.format == QW_PIXEL_RGBA32_PREMUL) {
                uint32_t x;
                uint32_t y;
                for (y = 0; y < dst.height; ++y) {
                    for (x = 0; x < dst.width; ++x) {
                        const uint8_t *p = test_cpixel(&dst, x, y);
                        if (p[0] > p[3] || p[1] > p[3] || p[2] > p[3]) {
                            CHECK(0);
                        }
                    }
                }
            }
            /* Same format: active bytes copied exactly. */
            if (src.format == dst.format) {
                CHECK(test_active_same(&dst, &src));
            }
        }
        CHECK(guards_ok_image(&src));
        CHECK(guards_ok_image(&dst));
        random_free(&src);
        random_free(&dst);

        /* premultiply / unpremultiply with random strides. */
        {
            QwPixelImage s;
            QwPixelImage d;
            uint32_t ww = 1u + rng_range(8u);
            uint32_t hh = 1u + rng_range(8u);
            size_t st = (size_t)ww * 4u + rng_range(9u);
            size_t dt = (size_t)ww * 4u + rng_range(9u);
            memset(&s, 0, sizeof(s));
            memset(&d, 0, sizeof(d));
            s.pixels = guard_new(st * (size_t)hh);
            s.size = st * (size_t)hh;
            s.stride = st;
            s.width = ww;
            s.height = hh;
            s.format = QW_PIXEL_RGBA32;
            d.pixels = guard_new(dt * (size_t)hh);
            d.size = dt * (size_t)hh;
            d.stride = dt;
            d.width = ww;
            d.height = hh;
            d.format = QW_PIXEL_RGBA32_PREMUL;
            randomize_pixels(&s);
            memset(d.pixels, 0xEE, d.size);
            CHECK_STATUS(qwpixel_premultiply(&s, &d), QW_PIXEL_OK);
            CHECK(test_padding_is_zero(&d));
            CHECK(guards_ok_image(&s));
            CHECK(guards_ok_image(&d));
            {
                uint32_t x;
                uint32_t y;
                for (y = 0; y < hh; ++y) {
                    for (x = 0; x < ww; ++x) {
                        const uint8_t *sp = test_cpixel(&s, x, y);
                        const uint8_t *dp = test_cpixel(&d, x, y);
                        if (sp[3] != dp[3] || dp[0] > dp[3] ||
                            dp[1] > dp[3] || dp[2] > dp[3]) {
                            CHECK(0);
                        }
                    }
                }
            }
            /* Reverse: unpremultiply back to straight; alpha preserved. */
            {
                QwPixelImage r;
                size_t rt = (size_t)ww * 4u + rng_range(9u);
                memset(&r, 0, sizeof(r));
                r.pixels = guard_new(rt * (size_t)hh);
                r.size = rt * (size_t)hh;
                r.stride = rt;
                r.width = ww;
                r.height = hh;
                r.format = QW_PIXEL_RGBA32;
                memset(r.pixels, 0xEE, r.size);
                CHECK_STATUS(qwpixel_unpremultiply(&d, &r), QW_PIXEL_OK);
                CHECK(test_padding_is_zero(&r));
                CHECK(guards_ok_image(&r));
                random_free(&r);
            }
            random_free(&s);
            random_free(&d);
        }
    }
}

static void fuzz_pack_crop(void) {
    int iter;
    for (iter = 0; iter < 80; ++iter) {
        QwPixelImage src;
        QwPixelImage back;
        QwPixelPlane planes[4];
        uint32_t c;
        size_t ch;
        size_t stride;
        random_image(&src);
        ch = test_channels(src.format);
        for (c = 0; c < (uint32_t)ch; ++c) {
            stride = (size_t)src.width + rng_range(9u);
            planes[c].data = guard_new(stride * (size_t)src.height);
            planes[c].stride = stride;
            planes[c].size = stride * (size_t)src.height;
            memset(planes[c].data, 0xEE, planes[c].size);
        }
        CHECK_STATUS(qwpixel_unpack(&src, planes, ch), QW_PIXEL_OK);
        for (c = 0; c < (uint32_t)ch; ++c) {
            CHECK(guard_ok(planes[c].data, planes[c].size));
            /* Plane padding zeroed. */
            {
                uint32_t y;
                for (y = 0; y < src.height; ++y) {
                    size_t i;
                    const uint8_t *row = planes[c].data + y * planes[c].stride;
                    for (i = src.width; i < planes[c].stride; ++i) {
                        if (row[i] != 0u) {
                            CHECK(0);
                        }
                    }
                }
            }
        }
        /* Pack into a fresh image and compare active bytes with the source. */
        {
            size_t bs = (size_t)src.width * ch + rng_range(9u);
            memset(&back, 0, sizeof(back));
            back.pixels = guard_new(bs * (size_t)src.height);
            back.size = bs * (size_t)src.height;
            back.stride = bs;
            back.width = src.width;
            back.height = src.height;
            back.format = src.format;
            memset(back.pixels, 0xEE, back.size);
            CHECK_STATUS(qwpixel_pack(planes, ch, &back), QW_PIXEL_OK);
            CHECK(test_padding_is_zero(&back));
            CHECK(test_active_same(&back, &src));
            CHECK(guard_ok(back.pixels, back.size));
            random_free(&back);
        }
        for (c = 0; c < (uint32_t)ch; ++c) {
            guard_free(planes[c].data);
        }
        /* Crop a random in-bounds rectangle. */
        {
            uint32_t x0 = rng_range(src.width);
            uint32_t y0 = rng_range(src.height);
            uint32_t w = 1u + rng_range(src.width - x0);
            uint32_t h = 1u + rng_range(src.height - y0);
            size_t cs = (size_t)w * ch + rng_range(9u);
            QwPixelImage crop;
            uint32_t x;
            uint32_t y;
            memset(&crop, 0, sizeof(crop));
            crop.pixels = guard_new(cs * (size_t)h);
            crop.size = cs * (size_t)h;
            crop.stride = cs;
            crop.width = w;
            crop.height = h;
            crop.format = src.format;
            memset(crop.pixels, 0xEE, crop.size);
            CHECK_STATUS(qwpixel_crop(&src, &crop, (int32_t)x0, (int32_t)y0, w,
                                      h),
                         QW_PIXEL_OK);
            CHECK(test_padding_is_zero(&crop));
            for (y = 0; y < h; ++y) {
                for (x = 0; x < w; ++x) {
                    if (memcmp(test_cpixel(&src, x0 + x, y0 + y),
                               test_cpixel(&crop, x, y), ch) != 0) {
                        CHECK(0);
                    }
                }
            }
            CHECK(guard_ok(crop.pixels, crop.size));
            random_free(&crop);
        }
        CHECK(guards_ok_image(&src));
        random_free(&src);
    }
}

static int cancel_random(void *context) {
    uint32_t *state = (uint32_t *)context;
    ++state[0];
    return (state[0] % 5u) == 0u;
}

static void fuzz_sample_composite(void) {
    int iter;
    for (iter = 0; iter < 120; ++iter) {
        QwPixelImage src;
        QwPixelImage dst;
        QwPixelSampleOptions sopts;
        QwPixelAffine m;
        uint32_t dw;
        uint32_t dh;
        QwPixelFormat dfmt;
        size_t dstride;
        uint32_t mode;
        uint32_t edge;
        int allow_alpha;
        uint32_t sample_cancel_state = 0;
        random_image(&src);
        mode = rng_range(4u); /* 0 = default */
        edge = rng_range(3u); /* 0 = default */
        /* Build a transform: scale 0.25..3, optional rotation/shear, shift. */
        {
            double scale = 0.25 + (double)rng_range(275u) / 100.0;
            double c = 1.0;
            double s = 0.0;
            if (rng_range(2u) != 0u) {
                /* 30-degree style rotation via exact-ish constants. */
                if (rng_range(2u) != 0u) {
                    c = 0.86602540378443864676;
                    s = 0.5;
                } else {
                    c = 0.70710678118654752440;
                    s = 0.70710678118654752440;
                }
                if ((int)rng_range(2u) == 0) {
                    s = -s;
                }
            }
            m.m00 = scale * c;
            m.m01 = scale * s;
            m.m02 = (double)rng_range(9u) - 2.0;
            m.m10 = -scale * s;
            m.m11 = scale * c;
            m.m12 = (double)rng_range(9u) - 2.0;
        }
        dw = 1u + rng_range(8u);
        dh = 1u + rng_range(8u);
        allow_alpha = !qwpixel_format_has_alpha(src.format) ||
                      rng_range(2u) != 0u;
        if (allow_alpha) {
            static const QwPixelFormat alpha_formats[2] = {
                QW_PIXEL_RGBA32, QW_PIXEL_RGBA32_PREMUL,
            };
            dfmt = qwpixel_format_has_alpha(src.format)
                       ? alpha_formats[rng_range(2u)]
                       : random_format();
        } else {
            static const QwPixelFormat noalpha[2] = {QW_PIXEL_GRAY8,
                                                     QW_PIXEL_RGB24};
            dfmt = noalpha[rng_range(2u)];
        }
        dstride = (size_t)dw * test_channels(dfmt) + rng_range(9u);
        memset(&dst, 0, sizeof(dst));
        dst.pixels = guard_new(dstride * (size_t)dh);
        dst.size = dstride * (size_t)dh;
        dst.stride = dstride;
        dst.width = dw;
        dst.height = dh;
        dst.format = dfmt;
        memset(dst.pixels, 0xEE, dst.size);
        qwpixel_sample_options_init(&sopts);
        sopts.mode = (QwPixelSampleMode)mode;
        sopts.edge = (QwPixelEdgeMode)edge;
        if (rng_range(4u) == 0u) {
            sopts.cancel = cancel_random;
            sopts.cancel_context = &sample_cancel_state;
        }
        {
            QwPixelStatus status =
                qwpixel_sample_affine(&src, &dst, &m, &sopts);
            if (qwpixel_format_has_alpha(src.format) && !allow_alpha) {
                CHECK(status == QW_PIXEL_ERR_UNSUPPORTED);
            } else {
                CHECK(status == QW_PIXEL_OK ||
                      status == QW_PIXEL_ERR_CANCELLED);
            }
            if (status == QW_PIXEL_OK) {
                CHECK(test_padding_is_zero(&dst));
                if (dst.format == QW_PIXEL_RGBA32_PREMUL) {
                    uint32_t x;
                    uint32_t y;
                    for (y = 0; y < dst.height; ++y) {
                        for (x = 0; x < dst.width; ++x) {
                            const uint8_t *p = test_cpixel(&dst, x, y);
                            if (p[0] > p[3] || p[1] > p[3] || p[2] > p[3]) {
                                CHECK(0);
                            }
                        }
                    }
                }
            }
            CHECK(guards_ok_image(&dst));
        }
        CHECK(guards_ok_image(&src));
        random_free(&dst);

        /* Composite the source at a random offset, possibly across edges. */
        {
            int32_t ox = (int32_t)rng_range(21u) - 8;
            int32_t oy = (int32_t)rng_range(21u) - 8;
            size_t cstride = (size_t)dw * test_channels(dfmt) + rng_range(9u);
            QwPixelImage cdst;
            QwPixelCompositeOptions copts2;
            uint32_t state = 0;
            memset(&cdst, 0, sizeof(cdst));
            cdst.pixels = guard_new(cstride * (size_t)dh);
            cdst.size = cstride * (size_t)dh;
            cdst.stride = cstride;
            cdst.width = dw;
            cdst.height = dh;
            cdst.format = dfmt;
            memset(cdst.pixels, 0xEE, cdst.size);
            qwpixel_composite_options_init(&copts2);
            copts2.opacity = (uint8_t)(1u + rng_range(255u));
            if (rng_range(5u) == 0u) {
                copts2.cancel = cancel_random;
                copts2.cancel_context = &state;
            }
            {
                QwPixelStatus status =
                    qwpixel_composite(&cdst, &src, ox, oy, &copts2);
                CHECK(status == QW_PIXEL_OK ||
                      status == QW_PIXEL_ERR_CANCELLED);
                if (status == QW_PIXEL_OK) {
                    CHECK(test_padding_is_zero(&cdst));
                }
                CHECK(guard_ok(cdst.pixels, cdst.size));
            }
            random_free(&cdst);
        }
        random_free(&src);
    }
}

static void fuzz_invalid_arguments(void) {
    int iter;
    for (iter = 0; iter < 200; ++iter) {
        QwPixelImage bad;
        uint8_t pixels[8];
        memset(&bad, 0, sizeof(bad));
        memset(pixels, 0x11, sizeof(pixels));
        bad.pixels = pixels;
        bad.width = 2;
        bad.height = 2;
        bad.format = QW_PIXEL_RGBA32;
        bad.stride = (size_t)rng_range(9u);
        bad.size = (size_t)rng_range(25u);
        /* Randomly corrupt one field; image_is_valid must agree with the
         * structural contract (no crash, boolean answer). */
        {
            int v = qwpixel_image_is_valid(&bad);
            int expect = bad.stride >= 8u && bad.size == bad.stride * 2u;
            CHECK_EQ(v, expect);
        }
        /* Force an invalid layout for the error-path calls below. */
        bad.size = 0;
        CHECK_EQ(qwpixel_image_is_valid(&bad), 0);
        /* Invalid-argument calls never modify the destination. */
        {
            QwPixelImage good;
            uint8_t buf[16];
            memset(buf, 0x33, sizeof(buf));
            memset(&good, 0, sizeof(good));
            good.pixels = buf;
            good.width = 2;
            good.height = 2;
            good.format = QW_PIXEL_RGBA32;
            good.stride = 8;
            good.size = 16;
            CHECK_STATUS(qwpixel_convert(&bad, &good),
                         QW_PIXEL_ERR_INVALID_ARGUMENT);
            CHECK_STATUS(qwpixel_composite(&good, &bad, 0, 0, NULL),
                         QW_PIXEL_ERR_INVALID_ARGUMENT);
            {
                size_t i;
                for (i = 0; i < sizeof(buf); ++i) {
                    if (buf[i] != 0x33) {
                        CHECK(0);
                        break;
                    }
                }
            }
        }
    }
}

int main(void) {
    fuzz_convert_premul();
    fuzz_pack_crop();
    fuzz_sample_composite();
    fuzz_invalid_arguments();
    return test_finish("quirewise_pixel_fuzz_smoke");
}
