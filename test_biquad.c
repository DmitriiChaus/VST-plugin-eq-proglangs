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

static float measure_gain(const BiquadCoefficients *coefficients, double frequency)
{
    BiquadState state = {0};
    const double omega = 6.283185307179586 * (frequency / 48000.0);
    double input_energy = 0.0;
    double output_energy = 0.0;

    // сравниваем энергии за целое число периодов после затухания перехода
    for (int i = 0; i < 1024; ++i) {
        const float input = (float)cos(omega * i);
        const float output = biquad_process(coefficients, &state, input);
        if (i >= 512) {
            input_energy += (double)input * input;
            output_energy += (double)output * output;
        }
    }

    return (float)sqrt(output_energy / input_energy);
}

static void test_shelf_gain(bool low_shelf, double gain_db, double q)
{
    BiquadCoefficients coefficients;
    const double transition_frequency = 6000.0;
    const bool designed = low_shelf
        ? biquad_make_low_shelf(&coefficients, 48000.0, transition_frequency, gain_db, q)
        : biquad_make_high_shelf(&coefficients, 48000.0, transition_frequency, gain_db, q);
    check(designed, "не удалось рассчитать коэффициенты полки");

    const float plateau_gain = (float)pow(10.0, gain_db / 20.0);
    const float low_gain = measure_gain(&coefficients, 0.0);
    const float middle_gain = measure_gain(&coefficients, transition_frequency);
    const float high_gain = measure_gain(&coefficients, 24000.0);

    // в середине перехода усиление в дб вдвое меньше усиления на полке
    check_close(low_gain, low_shelf ? plateau_gain : 1.0f, 1e-5f, "усиление внизу");
    check_close(middle_gain, sqrtf(plateau_gain), 1e-5f, "усиление в середине полки");
    check_close(high_gain, low_shelf ? 1.0f : plateau_gain, 1e-5f, "усиление вверху");
    printf("%s при %+.2f дб и q %.2f — внизу %.3f, в переходе %.3f, вверху %.3f\n",
           low_shelf ? "low shelf" : "high shelf", gain_db, q,
           low_gain, middle_gain, high_gain);
}

static void test_shelf_q(void)
{
    BiquadCoefficients low_q, high_q;
    check(biquad_make_low_shelf(&low_q, 48000.0, 6000.0, 12.0, 0.5),
          "расчёт полки с малой добротностью");
    check(biquad_make_low_shelf(&high_q, 48000.0, 6000.0, 12.0, 1.25),
          "расчёт полки с большой добротностью");

    // в середине перехода усиление от q не зависит, поэтому берём 3 кгц
    const float gain_low_q = measure_gain(&low_q, 3000.0);
    const float gain_high_q = measure_gain(&high_q, 3000.0);
    check(gain_high_q > gain_low_q + 0.01f, "добротность должна менять форму перехода");
    puts("изменение добротности изменило форму перехода полки");
}

int main(void)
{
    test_impulse();
    test_peak_gain(0.0, 1.0f);

    // удвоение амплитуды даёт примерно +6.02 дб
    const double double_gain_db = 20.0 * log10(2.0);
    test_peak_gain(double_gain_db, 2.0f);
    test_peak_gain(-double_gain_db, 0.5f);

    test_shelf_gain(true, double_gain_db, 0.707);
    test_shelf_gain(true, -double_gain_db, 1.25);
    test_shelf_gain(false, double_gain_db, 1.25);
    test_shelf_gain(false, -double_gain_db, 0.707);
    test_shelf_gain(true, 0.0, 0.707);
    test_shelf_gain(false, 0.0, 0.707);
    test_shelf_q();

    BiquadCoefficients coefficients;
    check(!biquad_make_peak(&coefficients, 48000.0, 24000.0, 6.0, 1.0),
          "фильтр принял частоту найквиста");
    puts("частота найквиста отклонена");

    puts("проверки для biquad, peak и полок пройдены");
    return EXIT_SUCCESS;
}
