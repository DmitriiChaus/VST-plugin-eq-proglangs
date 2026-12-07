#include "library.h"

#include <math.h>

static const double two_pi = 6.283185307179586;

static bool valid_filter_parameters(double sample_rate, double frequency,
                                    double gain_db, double q)
{
    return isfinite(sample_rate) && isfinite(frequency) &&
           isfinite(gain_db) && isfinite(q) &&
           sample_rate > 0.0 && frequency > 0.0 &&
           frequency < sample_rate * 0.5 && q > 0.0;
}

static bool save_stable_coefficients(BiquadCoefficients *coefficients,
                                     BiquadCoefficients candidate)
{
    // эти два условия удерживают оба полюса внутри единичного круга
    // тогда отклик на импульс затухает, и фильтр устойчив
    if (!isfinite(candidate.b0) || !isfinite(candidate.b1) ||
        !isfinite(candidate.b2) ||
        !(fabs(candidate.a2) < 1.0 && fabs(candidate.a1) < 1.0 + candidate.a2)) {
        return false;
    }

    *coefficients = candidate;
    return true;
}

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
    if (!valid_filter_parameters(sample_rate, frequency, gain_db, q)) {
        return false;
    }

    // при 0 дб и нулевом состоянии сигнал проходит без изменений
    if (gain_db == 0.0) {
        *coefficients = (BiquadCoefficients){.b0 = 1.0};
        return true;
    }

    // переводим частоту из герц в радианы на отсчёт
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

    return save_stable_coefficients(coefficients, peak);
}

static bool biquad_make_shelf(BiquadCoefficients *coefficients,
                              double sample_rate, double frequency,
                              double gain_db, double q, bool high_shelf)
{
    if (!valid_filter_parameters(sample_rate, frequency, gain_db, q)) {
        return false;
    }

    if (gain_db == 0.0) {
        *coefficients = (BiquadCoefficients){.b0 = 1.0};
        return true;
    }

    const double omega = two_pi * (frequency / sample_rate);
    const double amplitude = pow(10.0, gain_db / 40.0);
    const double alpha = (0.5 * sin(omega)) / q;
    const double damping = 2.0 * sqrt(amplitude) * alpha;

    // отражение полки по частоте меняет знак cos(omega)
    // при замене z на -z также меняются знаки членов первого порядка b1 и a1
    const double sign = high_shelf ? -1.0 : 1.0;
    const double cosine = sign * cos(omega);
    const double sum = amplitude + 1.0;
    const double difference = amplitude - 1.0;

    // общие части формул shelf из audio eq cookbook
    const double numerator = sum - difference * cosine;
    const double denominator = sum + difference * cosine;
    const double a0 = denominator + damping;

    const BiquadCoefficients shelf = {
        .b0 = amplitude * (numerator + damping) / a0,
        .b1 = sign * 2.0 * amplitude * (difference - sum * cosine) / a0,
        .b2 = amplitude * (numerator - damping) / a0,
        .a1 = -sign * 2.0 * (difference + sum * cosine) / a0,
        .a2 = (denominator - damping) / a0,
    };

    return save_stable_coefficients(coefficients, shelf);
}

bool biquad_make_low_shelf(BiquadCoefficients *coefficients,
                           double sample_rate, double frequency,
                           double gain_db, double q)
{
    return biquad_make_shelf(coefficients, sample_rate, frequency, gain_db, q, false);
}

bool biquad_make_high_shelf(BiquadCoefficients *coefficients,
                            double sample_rate, double frequency,
                            double gain_db, double q)
{
    return biquad_make_shelf(coefficients, sample_rate, frequency, gain_db, q, true);
}

bool stereo_eq_init(StereoEq *eq, double sample_rate,
                    const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT])
{
    StereoEq candidate = {.sample_rate = sample_rate};
    const StereoEqBandSettings low = settings[STEREO_EQ_LOW];
    const StereoEqBandSettings peak = settings[STEREO_EQ_PEAK];
    const StereoEqBandSettings high = settings[STEREO_EQ_HIGH];

    // сначала проверяем все полосы, потом применяем новые настройки
    if (!biquad_make_low_shelf(&candidate.coefficients[STEREO_EQ_LOW],
                              sample_rate, low.frequency, low.gain_db, low.q) ||
        !biquad_make_peak(&candidate.coefficients[STEREO_EQ_PEAK],
                          sample_rate, peak.frequency, peak.gain_db, peak.q) ||
        !biquad_make_high_shelf(&candidate.coefficients[STEREO_EQ_HIGH],
                               sample_rate, high.frequency, high.gain_db, high.q)) {
        return false;
    }

    *eq = candidate;
    return true;
}

void stereo_eq_reset(StereoEq *eq)
{
    for (size_t band = 0; band < STEREO_EQ_BAND_COUNT; ++band) {
        eq->left_state[band] = (BiquadState){0};
        eq->right_state[band] = (BiquadState){0};
    }
}

void stereo_eq_process(StereoEq *eq, const float *left_input, const float *right_input,
                       float *left_output, float *right_output, size_t frame_count)
{
    for (size_t frame = 0; frame < frame_count; ++frame) {
        float left = left_input[frame];
        float right = right_input[frame];

        // выход каждой полосы идёт на вход следующей
        // коэффициенты общие, у каждого канала своё состояние
        for (size_t band = 0; band < STEREO_EQ_BAND_COUNT; ++band) {
            const BiquadCoefficients *coefficients = &eq->coefficients[band];
            left = biquad_process(coefficients, &eq->left_state[band], left);
            right = biquad_process(coefficients, &eq->right_state[band], right);
        }

        left_output[frame] = left;
        right_output[frame] = right;
    }
}

double stereo_eq_response_db(const StereoEq *eq, double frequency)
{
    if (!isfinite(eq->sample_rate) || eq->sample_rate <= 0.0 ||
        !isfinite(frequency) || frequency < 0.0 || frequency > eq->sample_rate * 0.5) {
        return NAN;
    }

    const double omega = two_pi * (frequency / eq->sample_rate);
    const double cosine = cos(omega);
    const double sine = sin(omega);
    double gain_db = 0.0;

    for (size_t band = 0; band < STEREO_EQ_BAND_COUNT; ++band) {
        const BiquadCoefficients *c = &eq->coefficients[band];

        // умножаем числитель и знаменатель на exp(i * omega)
        // тогда вместо трёх степеней z остаются z, 1 и 1/z
        // hypot вычисляет модуль по действительной и мнимой частям
        const double numerator = hypot(c->b1 + (c->b0 + c->b2) * cosine,
                                       (c->b0 - c->b2) * sine);
        const double denominator = hypot(c->a1 + (1.0 + c->a2) * cosine,
                                         (1.0 - c->a2) * sine);

        // при последовательной обработке усиления перемножаются,
        // поэтому в децибелах их можно просто сложить
        gain_db += 20.0 * log10(numerator / denominator);
    }

    return gain_db;
}
