#ifndef EQ_LIBRARY_H
#define EQ_LIBRARY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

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
    StereoEqBandSettings current;
    StereoEqBandSettings target;
    uint32_t frames_left;
} StereoEqRamp;

typedef struct {
    BiquadCoefficients coefficients[STEREO_EQ_BAND_COUNT];
    BiquadState left_state[STEREO_EQ_BAND_COUNT];
    BiquadState right_state[STEREO_EQ_BAND_COUNT];
    double sample_rate;
    StereoEqRamp ramps[STEREO_EQ_BAND_COUNT];
} StereoEq;

// при успехе сохраняет коэффициенты и обнуляет состояние обоих каналов
// при ошибке прежние коэффициенты и состояние сохраняются
bool stereo_eq_init(StereoEq *eq, double sample_rate,
                    const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT]);

// вызывать в потоке обработки перед нужным блоком или его частью
// 0 мс применяет настройки сразу, при ошибке прежний переход продолжается
bool stereo_eq_set_band(StereoEq *eq, size_t band, StereoEqBandSettings settings,
                        double transition_ms);

// сбрасывает историю сигнала, сохраняя текущие настройки и ход перехода
void stereo_eq_reset(StereoEq *eq);

// передаются два отдельных буфера по frame_count отсчётов
// выход может совпадать со входом своего канала, остальные наложения исключены
void stereo_eq_process(StereoEq *eq, const float *left_input, const float *right_input,
                       float *left_output, float *right_output, size_t frame_count);

// эталонная обработка на c для сравнения с оптимизированной версией
void stereo_eq_process_scalar(StereoEq *eq, const float *left_input, const float *right_input,
                              float *left_output, float *right_output, size_t frame_count);

// усиление трёх полос в дб на заданной частоте в герцах
// от 0 до частоты найквиста включительно, за пределами диапазона возвращает nan
double stereo_eq_response_db(const StereoEq *eq, double frequency);

#ifdef __cplusplus
}
#endif

#endif
