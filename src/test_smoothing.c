#include "library.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const StereoEqBandSettings flat[STEREO_EQ_BAND_COUNT] = {
    [STEREO_EQ_LOW] = {.frequency = 200.0, .gain_db = 0.0, .q = 0.707},
    [STEREO_EQ_PEAK] = {.frequency = 1000.0, .gain_db = 0.0, .q = 1.0},
    [STEREO_EQ_HIGH] = {.frequency = 5000.0, .gain_db = 0.0, .q = 0.707},
};

static void check(bool passed, const char *message)
{
    if (!passed) {
        fprintf(stderr, "ошибка — %s\n", message);
        exit(EXIT_FAILURE);
    }
}

static void process_silence(StereoEq *eq, size_t frames)
{
    float left[128] = {0}, right[128] = {0};
    while (frames > 0) {
        const size_t count = frames > 128 ? 128 : frames;
        stereo_eq_process(eq, left, right, left, right, count);
        frames -= count;
    }
}

static void test_duration(int sample_rate)
{
    StereoEq eq;
    check(stereo_eq_init(&eq, sample_rate, flat), "начальные настройки");
    const StereoEqBandSettings target = {.frequency = 3000.0, .gain_db = 12.0, .q = 3.0};
    check(stereo_eq_set_band(&eq, STEREO_EQ_PEAK, target, 20.0), "запуск перехода");

    // за 10 мс частота, усиление и добротность должны пройти половину пути
    const size_t half = (size_t)sample_rate / 100;
    process_silence(&eq, half);
    check(fabs(stereo_eq_response_db(&eq, 2000.0) - 6.0) < 1e-8, "усиление в середине перехода");
    check(fabs(eq.ramps[STEREO_EQ_PEAK].current.q - 2.0) < 1e-9, "добротность в середине перехода");

    check(stereo_eq_set_band(&eq, STEREO_EQ_PEAK, target, 20.0), "повторная установка цели");
    process_silence(&eq, half - 1);
    check(eq.ramps[STEREO_EQ_PEAK].frames_left == 1, "длительность перехода");
    process_silence(&eq, 1);
    check(fabs(stereo_eq_response_db(&eq, 3000.0) - 12.0) < 1e-8, "конечное усиление");
    printf("при %d гц за 20 мс обработано %zu стереокадров\n", sample_rate, 2 * half);
}

static void test_new_target(void)
{
    StereoEq eq;
    check(stereo_eq_init(&eq, 48000.0, flat), "начальные настройки");
    StereoEqBandSettings target = flat[STEREO_EQ_PEAK];
    target.gain_db = 12.0;
    check(stereo_eq_set_band(&eq, STEREO_EQ_PEAK, target, 10.0), "первый переход");
    process_silence(&eq, 240);

    target.gain_db = -6.0;
    check(stereo_eq_set_band(&eq, STEREO_EQ_PEAK, target, 10.0), "смена цели");
    check(fabs(stereo_eq_response_db(&eq, 1000.0) - 6.0) < 1e-8, "скачок при смене цели");
    process_silence(&eq, 240);
    check(fabs(stereo_eq_response_db(&eq, 1000.0)) < 1e-8, "переход через ноль");

    StereoEqBandSettings invalid = target;
    invalid.q = 0.0;
    check(!stereo_eq_set_band(&eq, STEREO_EQ_PEAK, invalid, 10.0), "принято нулевое q");
    check(!stereo_eq_set_band(&eq, STEREO_EQ_PEAK, target, NAN), "принято некорректное время");
    check(!stereo_eq_set_band(&eq, STEREO_EQ_BAND_COUNT, target, 10.0), "принят неверный номер полосы");
    process_silence(&eq, 240);
    check(fabs(stereo_eq_response_db(&eq, 1000.0) + 6.0) < 1e-8, "ошибка прервала переход");
    puts("смена цели прошла плавно, неверные настройки отклонены");
}

static void test_audio_transition(void)
{
    StereoEq smooth;
    check(stereo_eq_init(&smooth, 48000.0, flat), "начальные настройки");
    StereoEq immediate = smooth;
    StereoEqBandSettings target = flat[STEREO_EQ_HIGH];
    target.gain_db = 12.0;
    check(stereo_eq_set_band(&smooth, STEREO_EQ_HIGH, target, 10.0), "плавная смена усиления");
    check(stereo_eq_set_band(&immediate, STEREO_EQ_HIGH, target, 0.0), "мгновенная смена усиления");

    // до переключения при нулевом усилении выход равен входу
    const float input = 0.25f;
    float left, right;
    stereo_eq_process(&immediate, &input, &input, &left, &right, 1);
    const float instant_step = fabsf(left - input);
    stereo_eq_process(&smooth, &input, &input, &left, &right, 1);
    const float smooth_step = fabsf(left - input);
    check(instant_step > 0.1f && smooth_step < 0.01f * instant_step, "слишком резкое начало перехода");
    printf("изменение первого отсчёта без сглаживания %.6f, со сглаживанием %.6f\n",
           instant_step, smooth_step);
}

static void test_zero_crossing(void)
{
    StereoEq eq;
    check(stereo_eq_init(&eq, 48000.0, flat), "начальные настройки");
    StereoEqBandSettings peak = flat[STEREO_EQ_PEAK];
    // шаг 15 / 480 равен 1/32 дб, поэтому один из кадров попадёт точно в ноль
    peak.gain_db = 7.5;
    check(stereo_eq_set_band(&eq, STEREO_EQ_PEAK, peak, 0.0), "установка усиления");

    // постоянный вход нужен, чтобы заметить разрыв при переходе через 0 дб
    const float input = 0.5f;
    float left, right;
    for (int i = 0; i < 480; ++i) {
        stereo_eq_process(&eq, &input, &input, &left, &right, 1);
    }

    peak.gain_db = -7.5;
    check(stereo_eq_set_band(&eq, STEREO_EQ_PEAK, peak, 10.0), "переход через ноль");
    for (int i = 0; i < 480; ++i) {
        const float previous = left;
        stereo_eq_process(&eq, &input, &input, &left, &right, 1);
        if (i == 239) {
            check(eq.ramps[STEREO_EQ_PEAK].current.gain_db == 0.0, "пропущен кадр с 0 дб");
        }
        // проверяем переход через ноль и следующие кадры, где проявился бы сброс задержек
        if (i >= 238 && i <= 245) {
            check(fabsf(left - previous) < 0.0001f, "скачок сигнала при переходе через ноль");
        }
    }
    puts("при переходе через 0 дб сигнал остался непрерывным");
}

static void test_block_boundaries(void)
{
    enum { count = 1024 };
    StereoEq full;
    check(stereo_eq_init(&full, 48000.0, flat), "начальные настройки");
    const StereoEqBandSettings targets[STEREO_EQ_BAND_COUNT] = {
        {100.0, 6.0, 0.8}, {2000.0, -6.0, 1.5}, {8000.0, 4.0, 0.9},
    };
    for (size_t band = 0; band < STEREO_EQ_BAND_COUNT; ++band) {
        check(stereo_eq_set_band(&full, band, targets[band], 15.0), "настройка полосы");
    }
    StereoEq split = full;
    float left[count], right[count], expected_left[count], expected_right[count];
    for (int i = 0; i < count; ++i) {
        left[i] = (float)sin(0.13 * i);
        right[i] = -left[i];
    }

    stereo_eq_process(&full, left, right, expected_left, expected_right, count);
    stereo_eq_process(&split, left, right, left, right, 0);
    for (size_t offset = 0; offset < count; offset += 73) {
        const size_t frames = count - offset < 73 ? count - offset : 73;
        stereo_eq_process(&split, left + offset, right + offset, left + offset, right + offset, frames);
    }
    for (int i = 0; i < count; ++i) {
        check(isfinite(left[i]) && left[i] == -right[i], "каналы изменяются несинхронно");
        check(left[i] == expected_left[i] && right[i] == expected_right[i],
              "результат зависит от размера блока");
    }
    puts("сглаживание в обоих каналах совпало при разбиении на блоки");
}

int main(void)
{
    test_duration(44100);
    test_duration(48000);
    test_duration(96000);
    test_new_target();
    test_audio_transition();
    test_zero_crossing();
    test_block_boundaries();
    puts("проверки плавного изменения параметров пройдены");
    return EXIT_SUCCESS;
}
