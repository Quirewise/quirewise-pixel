/* pixelbench: deterministic same-machine microbenchmark for quirewise-pixel.
 *
 * Usage: pixelbench [--repeats N]
 *
 * Every case runs one untimed warm-up call ("first") and then N repeats.
 * The JSON output reports first_ms, median_ms, min_ms, max_ms and p95_ms for
 * each case, plus a checksum of the produced bytes.  Run the executable in
 * three separate processes and aggregate the results externally; the tool
 * itself is a single process.  Public header only. */

#include "quirewise/pixel/pixel.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#endif

#define BENCH_BASE 512u
#define BENCH_MAX_REPEATS 64u

typedef struct BenchResult {
    const char *name;
    double first_ms;
    double median_ms;
    double min_ms;
    double max_ms;
    double p95_ms;
    uint32_t checksum;
} BenchResult;

static double now_ms(void) {
#if defined(_WIN32)
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)frequency.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
#endif
}

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    if (x < y) {
        return -1;
    }
    if (x > y) {
        return 1;
    }
    return 0;
}

static uint32_t fnv1a(const uint8_t *data, size_t size) {
    uint32_t hash = 2166136261u;
    size_t i;
    for (i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

static void summarize(const char *name, double first, double *samples,
                      uint32_t repeats, uint32_t checksum, BenchResult *out) {
    double sorted[BENCH_MAX_REPEATS];
    uint32_t i;
    uint32_t p95_index;
    for (i = 0; i < repeats; ++i) {
        sorted[i] = samples[i];
    }
    qsort(sorted, repeats, sizeof(double), compare_double);
    p95_index = (uint32_t)((95u * repeats + 99u) / 100u);
    if (p95_index == 0u) {
        p95_index = 1u;
    }
    if (p95_index > repeats) {
        p95_index = repeats;
    }
    out->name = name;
    out->first_ms = first;
    out->median_ms =
        (repeats % 2u == 0u) ? (sorted[repeats / 2u - 1u] + sorted[repeats / 2u]) / 2.0
                             : sorted[repeats / 2u];
    out->min_ms = sorted[0];
    out->max_ms = sorted[repeats - 1u];
    out->p95_ms = sorted[p95_index - 1u];
    out->checksum = checksum;
}

static uint32_t fill_pattern(QwPixelImage *image, uint32_t seed) {
    size_t i;
    uint32_t x = seed;
    for (i = 0; i < image->size; ++i) {
        x = x * 1664525u + 1013904223u;
        image->pixels[i] = (uint8_t)(x >> 24);
    }
    return x;
}

static int alloc_or_fail(QwPixelImage *image, uint32_t w, uint32_t h,
                         QwPixelFormat fmt) {
    memset(image, 0, sizeof(*image));
    if (qwpixel_image_alloc(image, w, h, fmt, 0) != QW_PIXEL_OK) {
        fprintf(stderr, "pixelbench: allocation failed for %ux%u\n", w, h);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    uint32_t repeats = 8u;
    uint32_t i;
    BenchResult results[16];
    uint32_t result_count = 0;
    QwPixelImage rgba;
    QwPixelImage rgb;
    QwPixelImage gray;
    QwPixelImage premul;
    QwPixelImage straight;
    QwPixelImage small;
    QwPixelImage scaled;
    QwPixelImage rotated;
    QwPixelImage crop;
    QwPixelImage backdrop;
    QwPixelPlane planes[4];
    QwPixelSampleOptions area_opts;
    QwPixelSampleOptions bilinear_opts;
    QwPixelCompositeOptions comp_opts;
    QwPixelAffine down2 = {2.0, 0.0, 0.0, 0.0, 2.0, 0.0};
    QwPixelAffine up4 = {0.25, 0.0, 0.0, 0.0, 0.25, 0.0};
    double c30 = 0.86602540378443864676;
    double s30 = 0.5;
    QwPixelAffine rot30 = {c30, s30, 256.0 - 256.0 * c30 - 256.0 * s30,
                           -s30, c30, 256.0 + 256.0 * s30 - 256.0 * c30};
    QwPixelAffine shear = {1.0, 0.25, -64.0, 0.0, 1.0, 0.0};
    volatile uint32_t sink = 0u;

    for (i = 1; i < (uint32_t)argc; ++i) {
        if (strcmp(argv[i], "--repeats") == 0 && i + 1u < (uint32_t)argc) {
            long value = strtol(argv[++i], NULL, 10);
            if (value < 1 || value > (long)BENCH_MAX_REPEATS) {
                fprintf(stderr, "pixelbench: --repeats must be 1..%u\n",
                        BENCH_MAX_REPEATS);
                return 2;
            }
            repeats = (uint32_t)value;
        } else {
            fprintf(stderr, "usage: pixelbench [--repeats N]\n");
            return 2;
        }
    }
    if (!alloc_or_fail(&rgba, BENCH_BASE, BENCH_BASE, QW_PIXEL_RGBA32) ||
        !alloc_or_fail(&rgb, BENCH_BASE, BENCH_BASE, QW_PIXEL_RGB24) ||
        !alloc_or_fail(&gray, BENCH_BASE, BENCH_BASE, QW_PIXEL_GRAY8) ||
        !alloc_or_fail(&premul, BENCH_BASE, BENCH_BASE,
                       QW_PIXEL_RGBA32_PREMUL) ||
        !alloc_or_fail(&straight, BENCH_BASE, BENCH_BASE, QW_PIXEL_RGBA32) ||
        !alloc_or_fail(&small, 128, 128, QW_PIXEL_RGBA32) ||
        !alloc_or_fail(&scaled, BENCH_BASE, BENCH_BASE, QW_PIXEL_RGBA32) ||
        !alloc_or_fail(&rotated, BENCH_BASE, BENCH_BASE, QW_PIXEL_RGBA32) ||
        !alloc_or_fail(&crop, 256, 256, QW_PIXEL_RGBA32) ||
        !alloc_or_fail(&backdrop, BENCH_BASE, BENCH_BASE, QW_PIXEL_RGBA32)) {
        return 2;
    }
    (void)fill_pattern(&rgb, 0x0BADF00Du);
    for (i = 0; i < 4u; ++i) {
        planes[i].data = (uint8_t *)malloc((size_t)BENCH_BASE * BENCH_BASE);
        if (planes[i].data == NULL) {
            return 2;
        }
        planes[i].stride = BENCH_BASE;
        planes[i].size = (size_t)BENCH_BASE * BENCH_BASE;
    }
    memset(&area_opts, 0, sizeof(area_opts));
    area_opts.struct_size = sizeof(area_opts);
    area_opts.mode = QW_PIXEL_SAMPLE_AREA;
    area_opts.edge = QW_PIXEL_EDGE_TRANSPARENT;
    memset(&bilinear_opts, 0, sizeof(bilinear_opts));
    bilinear_opts.struct_size = sizeof(bilinear_opts);
    bilinear_opts.mode = QW_PIXEL_SAMPLE_BILINEAR;
    bilinear_opts.edge = QW_PIXEL_EDGE_TRANSPARENT;
    memset(&comp_opts, 0, sizeof(comp_opts));
    comp_opts.struct_size = sizeof(comp_opts);
    comp_opts.opacity = 255u;

    {
        double samples[BENCH_MAX_REPEATS];
        double first;
        double t0;
        double t1;
        uint32_t hash = 0;
        uint32_t r;
        /* 1. RGB24 -> RGBA32 conversion (alpha 255). */
        t0 = now_ms();
        if (qwpixel_convert(&rgb, &rgba) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: convert_rgb_to_rgba failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(rgba.pixels, rgba.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_convert(&rgb, &rgba);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= rgba.pixels[r % rgba.size];
        }
        summarize("convert_rgb_to_rgba", first, samples, repeats, hash,
                  &results[result_count++]);
        (void)fill_pattern(&rgba, 0x12345678u);
        /* 2. RGB24 -> GRAY8. */
        t0 = now_ms();
        if (qwpixel_convert(&rgb, &gray) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: convert_rgb_to_gray failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(gray.pixels, gray.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_convert(&rgb, &gray);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= gray.pixels[r % gray.size];
        }
        summarize("convert_rgb_to_gray", first, samples, repeats, hash,
                  &results[result_count++]);
        /* 3. Premultiply. */
        t0 = now_ms();
        if (qwpixel_premultiply(&rgba, &premul) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: premultiply failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(premul.pixels, premul.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_premultiply(&rgba, &premul);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= premul.pixels[r % premul.size];
        }
        summarize("premultiply", first, samples, repeats, hash,
                  &results[result_count++]);
        /* 4. Unpremultiply. */
        t0 = now_ms();
        if (qwpixel_unpremultiply(&premul, &straight) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: unpremultiply failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(straight.pixels, straight.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_unpremultiply(&premul, &straight);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= straight.pixels[r % straight.size];
        }
        summarize("unpremultiply", first, samples, repeats, hash,
                  &results[result_count++]);
    }
    /* 5. Unpack / pack. */
    {
        double samples[BENCH_MAX_REPEATS];
        double first;
        double t0;
        double t1;
        uint32_t hash;
        uint32_t r;
        t0 = now_ms();
        if (qwpixel_unpack(&rgba, planes, 4) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: unpack failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(planes[0].data, planes[0].size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_unpack(&rgba, planes, 4);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= planes[r & 3u].data[r % planes[0].size];
        }
        summarize("unpack_rgba32", first, samples, repeats, hash,
                  &results[result_count++]);
        t0 = now_ms();
        if (qwpixel_pack(planes, 4, &straight) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: pack failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(straight.pixels, straight.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_pack(planes, 4, &straight);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= straight.pixels[r % straight.size];
        }
        summarize("pack_rgba32", first, samples, repeats, hash,
                  &results[result_count++]);
    }
    /* 6. 2x area downsample (512x512 -> 256x256). */
    {
        double samples[BENCH_MAX_REPEATS];
        double first;
        double t0;
        double t1;
        uint32_t hash;
        uint32_t r;
        qwpixel_image_release(&small);
        if (!alloc_or_fail(&small, 256, 256, QW_PIXEL_RGBA32)) {
            return 2;
        }
        t0 = now_ms();
        if (qwpixel_sample_affine(&rgba, &small, &down2, &area_opts) !=
            QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: area down2 failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(small.pixels, small.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_sample_affine(&rgba, &small, &down2, &area_opts);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= small.pixels[r % small.size];
        }
        summarize("area_down2_512_to_256", first, samples, repeats, hash,
                  &results[result_count++]);
        qwpixel_image_release(&small);
        if (!alloc_or_fail(&small, 128, 128, QW_PIXEL_RGBA32)) {
            return 2;
        }
        /* 7. 4x bilinear upsample (128x128 -> 512x512). */
        t0 = now_ms();
        if (qwpixel_sample_affine(&small, &scaled, &up4, &bilinear_opts) !=
            QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: bilinear up4 failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(scaled.pixels, scaled.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_sample_affine(&small, &scaled, &up4, &bilinear_opts);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= scaled.pixels[r % scaled.size];
        }
        summarize("bilinear_up4_128_to_512", first, samples, repeats, hash,
                  &results[result_count++]);
        qwpixel_image_release(&small);
    }
    /* 8/9. Rotate 30 degrees, area and bilinear. */
    {
        double samples[BENCH_MAX_REPEATS];
        double first;
        double t0;
        double t1;
        uint32_t hash;
        uint32_t r;
        t0 = now_ms();
        if (qwpixel_sample_affine(&rgba, &rotated, &rot30, &area_opts) !=
            QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: rotate30 area failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(rotated.pixels, rotated.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_sample_affine(&rgba, &rotated, &rot30, &area_opts);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= rotated.pixels[r % rotated.size];
        }
        summarize("rotate30_area_512", first, samples, repeats, hash,
                  &results[result_count++]);
        t0 = now_ms();
        if (qwpixel_sample_affine(&rgba, &rotated, &rot30, &bilinear_opts) !=
            QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: rotate30 bilinear failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(rotated.pixels, rotated.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_sample_affine(&rgba, &rotated, &rot30, &bilinear_opts);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= rotated.pixels[r % rotated.size];
        }
        summarize("rotate30_bilinear_512", first, samples, repeats, hash,
                  &results[result_count++]);
        /* 10. Shear, area (rotated/sheared path). */
        t0 = now_ms();
        if (qwpixel_sample_affine(&rgba, &rotated, &shear, &area_opts) !=
            QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: shear area failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(rotated.pixels, rotated.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_sample_affine(&rgba, &rotated, &shear, &area_opts);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= rotated.pixels[r % rotated.size];
        }
        summarize("shear_area_512", first, samples, repeats, hash,
                  &results[result_count++]);
    }
    /* 11. Composite 256x256 RGBA over 512x512 RGBA. */
    {
        double samples[BENCH_MAX_REPEATS];
        double first;
        double t0;
        double t1;
        uint32_t hash;
        uint32_t r;
        (void)fill_pattern(&crop, 0x00C0FFEEu);
        (void)fill_pattern(&backdrop, 0x55AA55AAu);
        t0 = now_ms();
        if (qwpixel_composite(&backdrop, &crop, 128, 128, &comp_opts) !=
            QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: composite failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(backdrop.pixels, backdrop.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_composite(&backdrop, &crop, 128, 128, &comp_opts);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= backdrop.pixels[r % backdrop.size];
        }
        summarize("composite_256_over_512", first, samples, repeats, hash,
                  &results[result_count++]);
    }
    /* 12. Crop 256x256 from 512x512. */
    {
        double samples[BENCH_MAX_REPEATS];
        double first;
        double t0;
        double t1;
        uint32_t hash;
        uint32_t r;
        t0 = now_ms();
        if (qwpixel_crop(&rgba, &crop, 128, 128, 256, 256) != QW_PIXEL_OK) {
            fprintf(stderr, "pixelbench: crop failed\n");
            return 3;
        }
        t1 = now_ms();
        first = t1 - t0;
        hash = fnv1a(crop.pixels, crop.size);
        for (r = 0; r < repeats; ++r) {
            t0 = now_ms();
            qwpixel_crop(&rgba, &crop, 128, 128, 256, 256);
            t1 = now_ms();
            samples[r] = t1 - t0;
            sink ^= crop.pixels[r % crop.size];
        }
        summarize("crop_256_from_512", first, samples, repeats, hash,
                  &results[result_count++]);
    }

    printf("{\"package\":\"quirewise-pixel\",\"version\":\"%s\","
           "\"abi\":%u,\"base\":%u,\"repeats\":%u,\"cases\":[",
           qwpixel_version_string(), (unsigned)qwpixel_abi_version(),
           BENCH_BASE, repeats);
    for (i = 0; i < result_count; ++i) {
        printf("%s{\"name\":\"%s\",\"first_ms\":%.4f,\"median_ms\":%.4f,"
               "\"min_ms\":%.4f,\"max_ms\":%.4f,\"p95_ms\":%.4f,"
               "\"checksum\":\"%08x\"}",
               i == 0u ? "" : ",", results[i].name, results[i].first_ms,
               results[i].median_ms, results[i].min_ms, results[i].max_ms,
               results[i].p95_ms, (unsigned)results[i].checksum);
    }
    printf("],\"sink\":%u}\n", (unsigned)sink);

    for (i = 0; i < 4u; ++i) {
        free(planes[i].data);
    }
    qwpixel_image_release(&rgba);
    qwpixel_image_release(&rgb);
    qwpixel_image_release(&gray);
    qwpixel_image_release(&premul);
    qwpixel_image_release(&straight);
    qwpixel_image_release(&scaled);
    qwpixel_image_release(&rotated);
    qwpixel_image_release(&crop);
    qwpixel_image_release(&backdrop);
    return 0;
}
