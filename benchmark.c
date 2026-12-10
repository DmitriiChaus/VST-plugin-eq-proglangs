#define _POSIX_C_SOURCE 200809L

#include "library.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum {
    signal_frames = 16384,
    passes_per_run = 128,
    run_count = 11
};

static const double sample_rate = 48000.0;
static const StereoEqBandSettings settings[STEREO_EQ_BAND_COUNT] = {
    [STEREO_EQ_LOW] = {.frequency = 200.0, .gain_db = 6.0, .q = 0.707},
    [STEREO_EQ_PEAK] = {.frequency = 1300.0, .gain_db = -4.0, .q = 1.2},
    [STEREO_EQ_HIGH] = {.frequency = 5200.0, .gain_db = 3.0, .q = 0.8},
};

typedef struct {
    float left[signal_frames];
    float right[signal_frames];
} StereoBuffer;

static StereoBuffer input;
static StereoBuffer output;
static StereoBuffer reference;

static void prepare_signal(void)
{
    // в каждом канале есть низкие, средние и высокие частоты
    // целое число периодов даёт непрерывный сигнал при повторении буфера
    const double two_pi = 6.283185307179586;
    for (size_t i = 0; i < signal_frames; ++i) {
        const double phase = two_pi * (double)i / signal_frames;
        input.left[i] = (float)(0.20 * sin(33 * phase) + 0.15 * sin(443 * phase)
                               + 0.10 * sin(3072 * phase));
        input.right[i] = (float)(0.18 * cos(51 * phase) + 0.12 * sin(683 * phase)
                                + 0.08 * cos(4096 * phase));
    }
}

static uint64_t time_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        perror("не удалось прочитать таймер");
        exit(EXIT_FAILURE);
    }
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static void process_signal(StereoEq *eq, size_t block_size, StereoBuffer *destination)
{
    for (size_t offset = 0; offset < signal_frames; offset += block_size) {
        stereo_eq_process(eq, input.left + offset, input.right + offset,
                          destination->left + offset, destination->right + offset, block_size);
    }
}

static void check_result(size_t block_size)
{
    // сравниваем оба канала с тем же сигналом, обработанным целиком
    for (size_t i = 0; i < signal_frames; ++i) {
        const float left_error = fabsf(output.left[i] - reference.left[i]);
        const float right_error = fabsf(output.right[i] - reference.right[i]);
        if (!(left_error <= 1e-6f && right_error <= 1e-6f)) {
            fprintf(stderr, "расхождение при размере блока %zu, кадр %zu\n", block_size, i);
            exit(EXIT_FAILURE);
        }
    }
}

static int compare_times(const void *first, const void *second)
{
    const uint64_t a = *(const uint64_t *)first;
    const uint64_t b = *(const uint64_t *)second;
    return (a > b) - (a < b);
}

static void benchmark_blocks(const StereoEq *initial, size_t block_size)
{
    if (block_size == 0 || signal_frames % block_size != 0) {
        fprintf(stderr, "размер блока должен делить длину сигнала без остатка\n");
        exit(EXIT_FAILURE);
    }

    StereoEq eq = *initial;
    process_signal(&eq, block_size, &output);
    check_result(block_size);

    // прогреваем код и данные до первого замера
    for (int pass = 0; pass < 8; ++pass) {
        process_signal(&eq, block_size, &output);
    }

    uint64_t durations[run_count];
    for (int run = 0; run < run_count; ++run) {
        // каждый замер начинаем с одинаковым состоянием фильтров
        eq = *initial;
        const uint64_t start = time_ns();
        for (int pass = 0; pass < passes_per_run; ++pass) {
            process_signal(&eq, block_size, &output);
        }
        durations[run] = time_ns() - start;

        // после последнего прохода сигнал должен оставаться конечным
        for (size_t i = 0; i < signal_frames; ++i) {
            if (!isfinite(output.left[i]) || !isfinite(output.right[i])) {
                fprintf(stderr, "некорректный выходной сигнал в кадре %zu\n", i);
                exit(EXIT_FAILURE);
            }
        }
    }

    // медиана меньше зависит от случайных задержек со стороны системы
    qsort(durations, run_count, sizeof durations[0], compare_times);
    const double frames = (double)signal_frames * passes_per_run;
    const double ns_per_frame = (double)durations[run_count / 2] / frames;
    const double us_per_block = ns_per_frame * (double)block_size / 1000.0;
    printf("блок %4zu — %.3f мкс на блок, %.3f нс на стереокадр\n",
           block_size, us_per_block, ns_per_frame);
}

int main(void)
{
    StereoEq eq;
    if (!stereo_eq_init(&eq, sample_rate, settings)) {
        fprintf(stderr, "не удалось настроить эквалайзер\n");
        return EXIT_FAILURE;
    }

    prepare_signal();
    StereoEq full = eq;
    stereo_eq_process(&full, input.left, input.right, reference.left, reference.right,
                      signal_frames);

#ifndef NDEBUG
    puts("отладочная сборка, для замеров производительности выбери release");
#endif
    printf("скалярная обработка на c, три полосы, стерео, %.0f гц\n", sample_rate);
    printf("медиана по %d замерам, по %d стереокадров в каждом\n",
           run_count, signal_frames * passes_per_run);
    const size_t block_sizes[] = {64, 256, 1024};
    for (size_t i = 0; i < sizeof block_sizes / sizeof block_sizes[0]; ++i) {
        benchmark_blocks(&eq, block_sizes[i]);
    }
    puts("обработка по блокам совпала с обработкой целого буфера");
    return EXIT_SUCCESS;
}
