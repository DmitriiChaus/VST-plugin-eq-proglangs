#include "library.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static void check(bool passed, const char *message)
{
    if (!passed) {
        fprintf(stderr, "ошибка — %s\n", message);
        exit(EXIT_FAILURE);
    }
}

static void check_close(float actual, float expected, float tolerance,
                        const char *message)
{
    if (!(fabsf(actual - expected) < tolerance)) {
        fprintf(stderr, "%s — ожидалось %.6f, получено %.6f\n",
                message, expected, actual);
        exit(EXIT_FAILURE);
    }
}

static void test_impulse(void)
{
    const BiquadCoefficients coefficients = {.b0 = 1.0, .a1 = -0.5};
    const float expected[] = {1.0f, 0.5f, 0.25f, 0.125f};
    BiquadState state = {0};

    // с этими коэффициентами после импульса выход каждый раз делится на два
    for (int i = 0; i < 4; ++i) {
        const float input = i == 0 ? 1.0f : 0.0f;
        const float output = biquad_process(&coefficients, &state, input);
        check_close(output, expected[i], 1e-6f, "импульсный отклик");
    }
    puts("импульсный отклик совпал с ожидаемым");
}

static void test_peak_gain(double gain_db, float expected)
{
    BiquadCoefficients coefficients;
    BiquadState state = {0};
    check(biquad_make_peak(&coefficients, 48000.0, 12000.0, gain_db, 1.0),
          "не удалось рассчитать коэффициенты peak");

    // при 48 кгц один период тона 12 кгц занимает четыре отсчёта
    // сначала даём переходному процессу затухнуть, потом измеряем выход
    const float tone[] = {1.0f, 0.0f, -1.0f, 0.0f};
    for (int i = 0; i < 256; ++i) {
        biquad_process(&coefficients, &state, tone[i % 4]);
    }

    const float output = biquad_process(&coefficients, &state, tone[0]);
    check_close(output, expected, 1e-5f, "усиление на центральной частоте");
    printf("peak на 12 кгц при %+.2f дб — амплитуда %.3f\n",
           gain_db, output);
}

int main(void)
{
    test_impulse();
    test_peak_gain(0.0, 1.0f);

    // удвоение амплитуды даёт примерно +6.02 дб
    const double double_gain_db = 20.0 * log10(2.0);
    test_peak_gain(double_gain_db, 2.0f);
    test_peak_gain(-double_gain_db, 0.5f);

    BiquadCoefficients coefficients;
    check(!biquad_make_peak(&coefficients, 48000.0, 24000.0, 6.0, 1.0),
          "фильтр принял частоту найквиста");
    puts("частота найквиста отклонена");

    puts("проверки для biquad пройдены");
    return EXIT_SUCCESS;
}
