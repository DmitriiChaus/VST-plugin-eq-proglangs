#include "library.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { FRAME_COUNT = 65 };

static const double sample_rate = 48000.0;
static const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT] = {
    [STEREO_EQ_LOW] = {.frequency = 200.0, .gain_db = 6.0, .q = 0.707},
    [STEREO_EQ_PEAK] = {.frequency = 1300.0, .gain_db = -4.0, .q = 1.2},
    [STEREO_EQ_HIGH] = {.frequency = 5200.0, .gain_db = 3.0, .q = 0.8},
};

static void check(bool passed, const char *message)
{
    if (!passed) {
        fprintf(stderr, "ошибка — %s\n", message);
        exit(EXIT_FAILURE);
    }
}

static void check_sample(float actual, float expected, size_t frame, const char *message)
{
    if (!(fabsf(actual - expected) < 1e-6f)) {
        fprintf(stderr, "%s, отсчёт %zu — ожидалось %.6f, получено %.6f\n",
                message, frame, expected, actual);
        exit(EXIT_FAILURE);
    }
}

static void test_cascade_and_channel_isolation(void)
{
    StereoEq eq;
    check(stereo_eq_init(&eq, sample_rate, settings), "не удалось настроить эквалайзер");

    const float impulse[FRAME_COUNT] = {1.0f};
    const float silence[FRAME_COUNT] = {0};
    float left_output[FRAME_COUNT];
    float right_output[FRAME_COUNT];
    stereo_eq_process(&eq, impulse, silence, left_output, right_output, FRAME_COUNT);

    // считаем эталон отдельно тремя одиночными фильтрами
    BiquadCoefficients low, peak, high;
    BiquadState low_state = {0}, peak_state = {0}, high_state = {0};
    check(biquad_make_low_shelf(&low, sample_rate, 200.0, 6.0, 0.707), "расчёт low shelf");
    check(biquad_make_peak(&peak, sample_rate, 1300.0, -4.0, 1.2), "расчёт peak");
    check(biquad_make_high_shelf(&high, sample_rate, 5200.0, 3.0, 0.8), "расчёт high shelf");

    for (size_t frame = 0; frame < FRAME_COUNT; ++frame) {
        const float after_low = biquad_process(&low, &low_state, impulse[frame]);
        const float after_peak = biquad_process(&peak, &peak_state, after_low);
        const float expected = biquad_process(&high, &high_state, after_peak);
        check_sample(left_output[frame], expected, frame, "отклик трёх полос");
        check(right_output[frame] == 0.0f, "импульс попал в соседний канал");
    }
    puts("отклик трёх полос совпал с эталоном, второй канал остался тихим");

    stereo_eq_reset(&eq);
    float reset_left[FRAME_COUNT];
    float reset_right[FRAME_COUNT];
    stereo_eq_process(&eq, silence, impulse, reset_left, reset_right, FRAME_COUNT);
    for (size_t frame = 0; frame < FRAME_COUNT; ++frame) {
        check(reset_left[frame] == 0.0f, "импульс попал в соседний канал после сброса");
        check_sample(reset_right[frame], left_output[frame], frame, "отклик после сброса");
    }
    puts("после сброса каналы обработали импульс одинаково");
}

static void test_split_blocks_in_place(void)
{
    StereoEq full;
    check(stereo_eq_init(&full, sample_rate, settings), "не удалось настроить эквалайзер");
    StereoEq split = full;
    float left[FRAME_COUNT];
    float right[FRAME_COUNT];
    float left_output[FRAME_COUNT];
    float right_output[FRAME_COUNT];

    for (size_t frame = 0; frame < FRAME_COUNT; ++frame) {
        left[frame] = (float)sin(0.15 * (double)frame);
        right[frame] = (float)cos(0.60 * (double)frame);
    }

    stereo_eq_process(&full, left, right, left_output, right_output, FRAME_COUNT);

    // два блока разной длины обрабатываем прямо во входных буферах
    const size_t first_block = 19;
    stereo_eq_process(&split, left, right, left, right, first_block);
    stereo_eq_process(&split, left + first_block, right + first_block,
                      left + first_block, right + first_block, FRAME_COUNT - first_block);

    for (size_t frame = 0; frame < FRAME_COUNT; ++frame) {
        check_sample(left[frame], left_output[frame], frame, "левый канал при обработке по частям");
        check_sample(right[frame], right_output[frame], frame, "правый канал при обработке по частям");
    }
    puts("обработка по частям на месте совпала с обработкой целого блока");
}

int main(void)
{
    test_cascade_and_channel_isolation();
    test_split_blocks_in_place();
    puts("проверки стереокаскада пройдены");
    return EXIT_SUCCESS;
}
