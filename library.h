#ifndef EQ_LIBRARY_H
#define EQ_LIBRARY_H

#include <stdbool.h>
#include <stddef.h>

// коэффициенты уже поделены на a0
typedef struct {
    double b0, b1, b2;
    double a1, a2;
} BiquadCoefficients;

// у каждого канала своё состояние, оно сохраняется между отсчётами
typedef struct {
    double z1, z2;
} BiquadState;

float biquad_process(const BiquadCoefficients *coefficients,
                     BiquadState *state, float input);

bool biquad_make_peak(BiquadCoefficients *coefficients,
                      double sample_rate, double frequency,
                      double gain_db, double q);

// у полок frequency задаёт середину перехода, а q влияет на его форму
bool biquad_make_low_shelf(BiquadCoefficients *coefficients,
                           double sample_rate, double frequency,
                           double gain_db, double q);

bool biquad_make_high_shelf(BiquadCoefficients *coefficients,
                            double sample_rate, double frequency,
                            double gain_db, double q);

enum {
    STEREO_EQ_LOW,
    STEREO_EQ_PEAK,
    STEREO_EQ_HIGH,
    STEREO_EQ_BAND_COUNT
};

typedef struct {
    double frequency;
    double gain_db;
    double q;
} StereoEqBandSettings;

typedef struct {
    BiquadCoefficients coefficients[STEREO_EQ_BAND_COUNT];
    BiquadState left_state[STEREO_EQ_BAND_COUNT];
    BiquadState right_state[STEREO_EQ_BAND_COUNT];
    double sample_rate;
} StereoEq;

// при успехе сохраняет коэффициенты и обнуляет состояние обоих каналов
// при ошибке прежние коэффициенты и состояние сохраняются
bool stereo_eq_init(StereoEq *eq, double sample_rate,
                    const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT]);

void stereo_eq_reset(StereoEq *eq);

// передаются два отдельных буфера по frame_count отсчётов
// выход может совпадать со входом своего канала, остальные наложения исключены
void stereo_eq_process(StereoEq *eq, const float *left_input, const float *right_input,
                       float *left_output, float *right_output, size_t frame_count);

// усиление трёх полос в дб на заданной частоте в герцах
// от 0 до частоты найквиста включительно, за пределами диапазона возвращает nan
double stereo_eq_response_db(const StereoEq *eq, double frequency);

#endif
