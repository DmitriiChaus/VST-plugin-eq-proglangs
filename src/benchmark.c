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
static StereoBuffer reference;
static const double tolerance = 1e-6;

typedef void (*ProcessBlock)(StereoEq *, const float *, const float *,
                             float *, float *, size_t);

typedef struct {
    const char *name;
    ProcessBlock process;
    StereoBuffer output;
    uint64_t durations[run_count];
} Implementation;

static Implementation implementations[] = {
    {.name = "c", .process = stereo_eq_process_scalar},
#ifdef EQ_USE_NEON
    {.name = "neon", .process = stereo_eq_process},
#endif
};

enum { implementation_count = sizeof implementations / sizeof implementations[0] };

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

static void process_signal(StereoEq *eq, size_t block_size, Implementation *impl)
{
    for (size_t offset = 0; offset < signal_frames; offset += block_size) {
        impl->process(eq, input.left + offset, input.right + offset,
                      impl->output.left + offset, impl->output.right + offset, block_size);
    }
}

static double check_result(const StereoBuffer *actual, const StereoBuffer *expected,
                           size_t block_size, const char *name)
{
    double maximum = 0.0;
    for (size_t i = 0; i < signal_frames; ++i) {
        const double left = fabs((double)actual->left[i] - expected->left[i]);
        const double right = fabs((double)actual->right[i] - expected->right[i]);
        // сравнение в такой форме также отклоняет nan в любом из каналов
        if (!(left <= tolerance && right <= tolerance)) {
            fprintf(stderr, "%s, блок %zu, кадр %zu — ошибка слева %.9g, справа %.9g\n",
                    name, block_size, i, left, right);
            exit(EXIT_FAILURE);
        }
        maximum = fmax(maximum, fmax(left, right));
    }
    return maximum;
}

static int compare_times(const void *first, const void *second)
{
    const uint64_t a = *(const uint64_t *)first;
    const uint64_t b = *(const uint64_t *)second;
    return (a > b) - (a < b);
}

static uint64_t measure(const StereoEq *initial, size_t block_size, Implementation *impl)
{
    // на старте каждого замера состояние одинаковое, между блоками оно сохраняется
    StereoEq eq = *initial;
    const uint64_t start = time_ns();
    for (int pass = 0; pass < passes_per_run; ++pass) {
        process_signal(&eq, block_size, impl);
    }
    const uint64_t elapsed = time_ns() - start;
    if (elapsed == 0) {
        fprintf(stderr, "недостаточная точность таймера\n");
        exit(EXIT_FAILURE);
    }
    return elapsed;
}

static void benchmark_blocks(const StereoEq *initial, size_t block_size)
{
    if (block_size == 0 || signal_frames % block_size != 0) {
        fprintf(stderr, "размер блока должен делить длину сигнала без остатка\n");
        exit(EXIT_FAILURE);
    }

    // проверяем первый проход по блокам относительно цельного буфера на c
    double maximum = 0.0;
    for (size_t i = 0; i < implementation_count; ++i) {
        Implementation *impl = &implementations[i];
        StereoEq eq = *initial;
        process_signal(&eq, block_size, impl);
        const double error = check_result(&impl->output, &reference, block_size, impl->name);
        maximum = fmax(maximum, error);
        for (int pass = 0; pass < 8; ++pass) {
            process_signal(&eq, block_size, impl);
        }
    }

    for (int run = 0; run < run_count; ++run) {
        // чередуем порядок запуска, чтобы одна версия не шла первой каждый раз
        for (size_t i = 0; i < implementation_count; ++i) {
            const size_t index = (i + (size_t)run) % implementation_count;
            Implementation *impl = &implementations[index];
            impl->durations[run] = measure(initial, block_size, impl);
        }

        // после 128 проходов проверяем последний буфер уже с накопленной историей
#ifdef EQ_USE_NEON
        const double error = check_result(&implementations[1].output, &implementations[0].output,
                                          block_size, "neon");
        maximum = fmax(maximum, error);
#else
        for (size_t i = 0; i < signal_frames; ++i) {
            if (!isfinite(implementations[0].output.left[i]) ||
                !isfinite(implementations[0].output.right[i])) {
                fprintf(stderr, "некорректный выходной сигнал в кадре %zu\n", i);
                exit(EXIT_FAILURE);
            }
        }
#endif
    }

    printf("\nблок %zu — максимальная ошибка %.9g\n", block_size, maximum);
    const double frames = (double)signal_frames * passes_per_run;
    double ns_per_frame[implementation_count];
    for (size_t i = 0; i < implementation_count; ++i) {
        Implementation *impl = &implementations[i];
        qsort(impl->durations, run_count, sizeof impl->durations[0], compare_times);
        ns_per_frame[i] = (double)impl->durations[run_count / 2] / frames;
        const double us_per_block = ns_per_frame[i] * (double)block_size / 1000.0;
        printf("%-4s  %.3f мкс на блок, %.3f нс на стереокадр\n",
               impl->name, us_per_block, ns_per_frame[i]);
    }

#ifdef EQ_USE_NEON
    // при ускорении вдвое за секунду обрабатываем на 100% больше кадров,
    // а время обработки того же блока уменьшается на 50%
    const double speedup = ns_per_frame[0] / ns_per_frame[1];
    printf("ускорение %.3f×, производительность %+.2f%%, время обработки %+.2f%%\n",
           speedup, (speedup - 1.0) * 100.0, (1.0 / speedup - 1.0) * 100.0);
#endif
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
    stereo_eq_process_scalar(&full, input.left, input.right, reference.left, reference.right,
                             signal_frames);

#ifndef NDEBUG
    puts("отладочная сборка, для замеров производительности выбери release");
#endif
#ifdef EQ_USE_NEON
    puts("сравнение скалярной версии на c и arm64 neon");
#else
    puts("сборка без neon, замеряется только скалярная версия на c");
#endif
    printf("три полосы, постоянные параметры, стерео, %.0f гц\n", sample_rate);
    printf("медиана по %d замерам, по %d стереокадров в каждом\n",
           run_count, signal_frames * passes_per_run);
    const size_t block_sizes[] = {64, 256, 1024};
    for (size_t i = 0; i < sizeof block_sizes / sizeof block_sizes[0]; ++i) {
        benchmark_blocks(&eq, block_sizes[i]);
    }
    printf("\nпроверки пройдены, допустимая ошибка %.9g\n", tolerance);
    return EXIT_SUCCESS;
}
