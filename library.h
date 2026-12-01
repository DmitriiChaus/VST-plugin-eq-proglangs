#ifndef EQ_LIBRARY_H
#define EQ_LIBRARY_H

#include <stdbool.h>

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

#endif
