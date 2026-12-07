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

static void check_gain(double frequency, double actual, double expected, double tolerance)
{
    if (!(fabs(actual - expected) <= tolerance)) {
        fprintf(stderr, "на %.0f гц ожидалось %.6f дб, получено %.6f дб\n",
                frequency, expected, actual);
        exit(EXIT_FAILURE);
    }
}

static void test_flat_response(void)
{
    const StereoEqBandSettings flat[STEREO_EQ_BAND_COUNT] = {
        [STEREO_EQ_LOW] = {.frequency = 200.0, .gain_db = 0.0, .q = 0.707},
        [STEREO_EQ_PEAK] = {.frequency = 1300.0, .gain_db = 0.0, .q = 1.2},
        [STEREO_EQ_HIGH] = {.frequency = 5200.0, .gain_db = 0.0, .q = 0.8},
    };
    StereoEq eq;
    check(stereo_eq_init(&eq, 48000.0, flat), "не удалось настроить эквалайзер");

    for (int frequency = 0; frequency <= 24000; frequency += 100) {
        check_gain(frequency, stereo_eq_response_db(&eq, frequency), 0.0, 1e-10);
    }

    check(isnan(stereo_eq_response_db(&eq, -1.0)), "принята отрицательная частота");
    check(isnan(stereo_eq_response_db(&eq, 24001.0)), "принята частота выше найквиста");
    check(isnan(stereo_eq_response_db(&eq, NAN)), "принято некорректное значение частоты");
    puts("при нулевом усилении всех полос ачх ровная");
}

static double measure_gain_db(StereoEq eq, int sample_rate, double frequency)
{
    // обрабатываем копию, чтобы каждый тон начинался с нулевого состояния
    stereo_eq_reset(&eq);
    const double omega = 6.283185307179586 * (frequency / sample_rate);
    const int window = sample_rate / 10;
    double input_energy = 0.0;
    double output_energy = 0.0;

    // первые 100 мс отводим на затухание переходного процесса
    // за следующие 100 мс каждый из тестовых тонов проходит целое число периодов
    for (int i = 0; i < 2 * window; ++i) {
        const float input = (float)cos(omega * i);
        float left, right;
        const float silence = 0.0f;
        stereo_eq_process(&eq, &input, &silence, &left, &right, 1);
        if (i >= window) {
            input_energy += (double)input * input;
            output_energy += (double)left * left;
        }
    }

    // отношение энергий уже содержит квадрат амплитуды, поэтому множитель равен 10
    return 10.0 * log10(output_energy / input_energy);
}

static void test_combined_response(int sample_rate)
{
    const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT] = {
        [STEREO_EQ_LOW] = {.frequency = 200.0, .gain_db = 6.0, .q = 0.707},
        [STEREO_EQ_PEAK] = {.frequency = 1300.0, .gain_db = -4.0, .q = 1.2},
        [STEREO_EQ_HIGH] = {.frequency = 5200.0, .gain_db = 3.0, .q = 0.8},
    };
    StereoEq eq;
    check(stereo_eq_init(&eq, sample_rate, settings), "не удалось настроить три полосы");

    // на краях диапазона остаётся только усиление соответствующей полки
    check_gain(0.0, stereo_eq_response_db(&eq, 0.0), 6.0, 1e-7);
    const double nyquist = sample_rate * 0.5;
    check_gain(nyquist, stereo_eq_response_db(&eq, nyquist), 3.0, 1e-7);

    const double frequencies[] = {50.0, 200.0, 800.0, 1300.0, 5200.0, 12000.0, 20000.0};
    for (size_t i = 0; i < sizeof frequencies / sizeof frequencies[0]; ++i) {
        const double frequency = frequencies[i];
        const double calculated = stereo_eq_response_db(&eq, frequency);
        const double measured = measure_gain_db(eq, sample_rate, frequency);
        check_gain(frequency, calculated, measured, 0.001);
        printf("%5.0f гц — расчёт %+.4f дб, измерение %+.4f дб\n",
               frequency, calculated, measured);
    }
    printf("при частоте дискретизации %d гц расчёт совпал с измерениями\n", sample_rate);
}

int main(void)
{
    test_flat_response();
    test_combined_response(44100);
    test_combined_response(48000);
    test_combined_response(96000);
    puts("проверки суммарной ачх пройдены");
    return EXIT_SUCCESS;
}
