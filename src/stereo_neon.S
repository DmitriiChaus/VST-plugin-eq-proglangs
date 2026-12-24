// x0 — коэффициенты трёх полос, x1 и x2 — состояния левого и правого каналов
// x3 и x4 — входы, x5 и x6 — выходы, x7 — число стереокадров
// младший элемент вектора — левый канал, старший — правый

.text
.p2align 4
#ifdef __APPLE__
.globl _stereo_eq_neon_fixed
_stereo_eq_neon_fixed:
#else
.globl stereo_eq_neon_fixed
.type stereo_eq_neon_fixed, %function
stereo_eq_neon_fixed:
#endif
    cbz x7, 2f

    // на полосу приходится пять double: b0, b1, b2, a1, a2
    // меняем знак коэффициентов обратной связи один раз на блок
    ldr  q16, [x0]
    ldr  d17, [x0, #16]
    ldur q18, [x0, #24]
    fneg v18.2d, v18.2d
    ldur q19, [x0, #40]
    ldr  d20, [x0, #56]
    ldr  q21, [x0, #64]
    fneg v21.2d, v21.2d
    ldr  q22, [x0, #80]
    ldr  d23, [x0, #96]
    ldur q24, [x0, #104]
    fneg v24.2d, v24.2d

    // из двух пар (z1, z2) собираем векторы (z1 л, z1 п) и (z2 л, z2 п)
    ldp q0, q1, [x1]
    ldp q2, q3, [x2]
    zip1 v25.2d, v0.2d, v2.2d
    zip2 v26.2d, v0.2d, v2.2d
    zip1 v27.2d, v1.2d, v3.2d
    zip2 v28.2d, v1.2d, v3.2d
    ldr q0, [x1, #32]
    ldr q2, [x2, #32]
    zip1 v29.2d, v0.2d, v2.2d
    zip2 v30.2d, v0.2d, v2.2d

    // один биквад в транспонированной прямой форме ii
    // y = z1 + b0*x, z1 = b1*x - a1*y + z2, z2 = b2*x - a2*y
    // между полосами округляем выход до float, как в biquad_process
.macro biquad z1, z2, b01, b2, feedback
    fmla  \z1\().2d, v0.2d, \b01\().d[0]
    fmul  v1.2d, \z1\().2d, \feedback\().d[0]
    fmul  v2.2d, \z1\().2d, \feedback\().d[1]
    fcvtn v3.2s, \z1\().2d
    fmla  v1.2d, v0.2d, \b01\().d[1]
    fmla  v2.2d, v0.2d, \b2\().d[0]
    fadd  \z1\().2d, v1.2d, \z2\().2d
    mov   \z2\().16b, v2.16b
.endm

1:
    ldr s0, [x3], #4
    ld1 {v0.s}[1], [x4], #4
    fcvtl v0.2d, v0.2s
    biquad v25, v26, v16, v17, v18
    fcvtl v0.2d, v3.2s
    biquad v27, v28, v19, v20, v21
    fcvtl v0.2d, v3.2s
    biquad v29, v30, v22, v23, v24
    str s3, [x5], #4
    st1 {v3.s}[1], [x6], #4
    subs x7, x7, #1
    b.ne 1b

    // возвращаем задержки в структуры c для следующего блока
    zip1 v0.2d, v25.2d, v26.2d
    zip2 v1.2d, v25.2d, v26.2d
    zip1 v2.2d, v27.2d, v28.2d
    zip2 v3.2d, v27.2d, v28.2d
    zip1 v4.2d, v29.2d, v30.2d
    zip2 v5.2d, v29.2d, v30.2d
    stp q0, q2, [x1]
    stp q1, q3, [x2]
    str q4, [x1, #32]
    str q5, [x2, #32]
2:
    ret

#ifndef __APPLE__
.size stereo_eq_neon_fixed, .-stereo_eq_neon_fixed
.section .note.GNU-stack,"",%progbits
#endif
