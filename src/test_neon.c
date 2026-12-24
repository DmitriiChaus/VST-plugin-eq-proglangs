#include "library.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { frame_count = 4099 };
static const double tolerance = 1e-6;
static const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT] = {
    [STEREO_EQ_LOW] = {135.0, 7.0, 0.8},
    [STEREO_EQ_PEAK] = {1560.0, -5.0, 2.2},
    [STEREO_EQ_HIGH] = {7500.0, 3.5, 0.707},
};

static void check(bool passed, const char *message)
{
    if (!passed) {
        fprintf(stderr, "ошибка — %s\n", message);
        exit(EXIT_FAILURE);
    }
}

static double compare_samples(const float *actual, const float *expected)
{
    double maximum = 0.0;
    for (size_t i = 0; i < frame_count; ++i) {
        const double error = fabs((double)actual[i] - expected[i]);
        if (!(error <= tolerance)) {
            fprintf(stderr, "кадр %zu — c %.9g, neon %.9g, ошибка %.9g\n",
                    i, expected[i], actual[i], error);
            exit(EXIT_FAILURE);
        }
        maximum = fmax(maximum, error);
    }
    return maximum;
}

static void check_state(const BiquadState *actual, const BiquadState *expected)
{
    for (size_t i = 0; i < STEREO_EQ_BAND_COUNT; ++i) {
        check(fabs(actual[i].z1 - expected[i].z1) <= tolerance &&
              fabs(actual[i].z2 - expected[i].z2) <= tolerance,
              "состояние фильтра после обработки расходится с версией на c");
    }
}

static void test_blocks(double sample_rate, bool smoothing)
{
    StereoEq scalar;
    check(stereo_eq_init(&scalar, sample_rate, settings), "начальные настройки");
    if (smoothing) {
        // переходы заканчиваются в разные моменты внутри блока
        const StereoEqBandSettings low = {240.0, -2.0, 0.9};
        const StereoEqBandSettings peak = {1900.0, 4.0, 1.4};
        check(stereo_eq_set_band(&scalar, STEREO_EQ_LOW, low, 1.5), "смена low shelf");
        check(stereo_eq_set_band(&scalar, STEREO_EQ_PEAK, peak, 3.5), "смена peak");
    }
    StereoEq neon = scalar;

    float left[frame_count], right[frame_count];
    float reference_left[frame_count], reference_right[frame_count];
    for (size_t i = 0; i < frame_count; ++i) {
        left[i] = (float)(0.25 * sin(0.074 * (double)i) + 0.18 * cos(0.6 * (double)i));
        right[i] = (float)(0.32 * cos(1.37 * (double)i));
    }
    left[0] = 1.0f;
    right[1] = -1.0f;
    stereo_eq_process_scalar(&scalar, left, right, reference_left, reference_right, frame_count);

    // вектор содержит два канала, поэтому размер блока может быть любым
    const size_t blocks[] = {1, 63, 512, 3, 64, 256, 1024};
    size_t offset = 0;
    size_t block = 0;
    while (offset < frame_count) {
        size_t count = blocks[block % (sizeof blocks / sizeof blocks[0])];
        if (count > frame_count - offset) {
            count = frame_count - offset;
        }
        stereo_eq_process(&neon, left + offset, right + offset, left + offset, right + offset, count);
        offset += count;
        ++block;
    }

    const double error_left = compare_samples(left, reference_left);
    const double error_right = compare_samples(right, reference_right);
    check_state(neon.left_state, scalar.left_state);
    check_state(neon.right_state, scalar.right_state);
    printf("%.0f гц, %s — максимальная ошибка %.9g\n",
           sample_rate, smoothing ? "со сглаживанием" : "постоянные параметры",
           fmax(error_left, error_right));
}

static void test_buffer_edges(void)
{
    StereoEq eq;
    check(stereo_eq_init(&eq, 48000.0, settings), "начальные настройки");
    stereo_eq_process(&eq, NULL, NULL, NULL, NULL, 0);

    // перед буфером и после него оставляем контрольные значения
    const float left[] = {1.0f, 0.0f, 0.0f};
    const float right[] = {0.0f, 0.0f, 0.0f};
    float out_left[] = {10.0f, NAN, NAN, NAN, 20.0f};
    float out_right[] = {30.0f, NAN, NAN, NAN, 40.0f};
    stereo_eq_process(&eq, left, right, out_left + 1, out_right + 1, 3);
    check(out_left[0] == 10.0f && out_left[4] == 20.0f &&
          out_right[0] == 30.0f && out_right[4] == 40.0f, "запись за границу буфера");
    for (int i = 1; i <= 3; ++i) {
        check(isfinite(out_left[i]) && out_right[i] == 0.0f, "ошибка обработки короткого блока");
    }
    puts("границы буферов и независимость каналов проверены");
}

int main(void)
{
    const double rates[] = {44100.0, 48000.0, 96000.0};
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; ++i) {
        test_blocks(rates[i], false);
        test_blocks(rates[i], true);
    }
    test_buffer_edges();
    puts("проверки neon пройдены");
    return EXIT_SUCCESS;
}
