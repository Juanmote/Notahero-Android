/* Runtime base para el recomp de NOT A HERO (x86_64 Linux -> C nativo) */
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>

typedef union {
    uint64_t q[2]; uint32_t d[4]; uint16_t w[8]; uint8_t b[16];
    int64_t sq[2]; int32_t sd[4]; int16_t sw[8]; int8_t sb[16];
    double f64[2]; float f32[4];
} xmm_t;

typedef struct Cpu {
    uint64_t r[16];
    xmm_t x[16];
    uint64_t fsbase;
    double st[8];
    int top;
    uint16_t fsw;
    void *stack_mem;
} Cpu;

typedef void (*gfn)(Cpu *);

typedef uint8_t  __attribute__((may_alias, aligned(1))) u8a;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32a;
typedef uint64_t __attribute__((may_alias, aligned(1))) u64a;
typedef float    __attribute__((may_alias, aligned(1))) f32a;
typedef double   __attribute__((may_alias, aligned(1))) f64a;
typedef xmm_t    __attribute__((may_alias, aligned(1))) xmma;

#define PTR(a) ((uintptr_t)(a))
#define LD8(a)  (*(u8a  *)PTR(a))
#define LD16(a) (*(u16a *)PTR(a))
#define LD32(a) (*(u32a *)PTR(a))
#define LD64(a) (*(u64a *)PTR(a))
#define LDF32(a) (*(f32a *)PTR(a))
#define LDF64(a) (*(f64a *)PTR(a))
#define LDX(a)  (*(xmma *)PTR(a))
#define ST8(a, v)  (*(u8a  *)PTR(a) = (uint8_t)(v))
#define ST16(a, v) (*(u16a *)PTR(a) = (uint16_t)(v))
#define ST32(a, v) (*(u32a *)PTR(a) = (uint32_t)(v))
#define ST64(a, v) (*(u64a *)PTR(a) = (uint64_t)(v))
#define STF32(a, v) (*(f32a *)PTR(a) = (v))
#define STF64(a, v) (*(f64a *)PTR(a) = (v))
#define STX(a, v) (*(xmma *)PTR(a) = (v))

#define PAR(v) (!__builtin_parity((uint8_t)(v)))

/* llamadas */
void rt_call(Cpu *c, uint64_t target);          /* llamada indirecta (dirección invitada) */
void rt_jump_fail(Cpu *c, uint64_t from, uint64_t target);
void rt_unimpl(Cpu *c, uint64_t addr, const char *what);
void rt_cpuid(Cpu *c);

static inline uint32_t rt_cvtt32(double v) {
    if (!(v > -2147483649.0 && v < 2147483648.0)) return 0x80000000u;
    return (uint32_t)(int32_t)v;
}
static inline uint64_t rt_cvtt64(double v) {
    if (!(v >= -9223372036854775808.0 && v < 9223372036854775808.0)) return 0x8000000000000000ull;
    return (uint64_t)(int64_t)v;
}
static inline float rt_f32_from_bits(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static inline uint32_t rt_bits_f32(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }

/* atómicos */
#define ATOMIC_XADD(T, a, v) __atomic_fetch_add((T *)PTR(a), (T)(v), __ATOMIC_SEQ_CST)
#define ATOMIC_XCHG(T, a, v) __atomic_exchange_n((T *)PTR(a), (T)(v), __ATOMIC_SEQ_CST)
