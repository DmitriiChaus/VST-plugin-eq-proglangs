#include "library.h"

#include <math.h>

float biquad_process(const BiquadCoefficients *coefficients,
                     BiquadState *state, float input)
{
    // сначала считаем выход, потом обновляем z1, пока в z2 ещё старое значение
    const double output = coefficients->b0 * input + state->z1;
    state->z1 = coefficients->b1 * input - coefficients->a1 * output
                + state->z2;
    state->z2 = coefficients->b2 * input - coefficients->a2 * output;
    return (float)output;
}

bool biquad_make_peak(BiquadCoefficients *coefficients,
                      double sample_rate, double frequency,
                      double gain_db, double q)
{
    if (!isfinite(sample_rate) || !isfinite(frequency) ||
        !isfinite(gain_db) || !isfinite(q) ||
        sample_rate <= 0.0 || frequency <= 0.0 ||
        frequency >= sample_rate * 0.5 || q <= 0.0) {
        return false;
    }

    // при 0 дб и нулевом состоянии сигнал проходит без изменений
    if (gain_db == 0.0) {
        *coefficients = (BiquadCoefficients){.b0 = 1.0};
        return true;
    }

    // переводим частоту из герц в радианы на отсчёт
    const double two_pi = 6.283185307179586;
    const double omega = two_pi * (frequency / sample_rate);

    // в формуле peak нужен корень из линейного усиления,
    // поэтому делим децибелы на 40 вместо 20
    const double amplitude = pow(10.0, gain_db / 40.0);

    // чем больше q, тем уже полоса вокруг центральной частоты
    const double alpha = (0.5 * sin(omega)) / q;

    // делим коэффициенты на a0 заранее, чтобы не делить каждый отсчёт
    const double a0 = 1.0 + alpha / amplitude;
    const double middle = -2.0 * cos(omega) / a0;

    const BiquadCoefficients peak = {
        .b0 = (1.0 + alpha * amplitude) / a0,
        .b1 = middle,
        .b2 = (1.0 - alpha * amplitude) / a0,
        .a1 = middle,
        .a2 = (1.0 - alpha / amplitude) / a0,
    };

    // эти два условия удерживают оба полюса внутри единичного круга
    // тогда отклик на импульс затухает, и фильтр устойчив
    if (!isfinite(peak.b0) || !isfinite(peak.b2) ||
        !(fabs(peak.a2) < 1.0 && fabs(peak.a1) < 1.0 + peak.a2)) {
        return false;
    }

    *coefficients = peak;
    return true;
}
