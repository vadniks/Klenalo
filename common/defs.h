// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

//#define TESTING

#if __STDC_VERSION__ < 202311L /*C23*/ || !defined(__clang__) /*extensions*/ || !defined(__GNUC__) /*glibc*/ || \
    !defined(__linux__) /*api*/ || !defined(_GNU_SOURCE) /*api*/ || !defined(__x86_64__) || \
    !__LITTLE_ENDIAN__ || !defined(__LP64__) /*long=pointer=64bits*/ || \
    !defined(__SSE4_2__) || !defined(__AVX2__) /*where's fuckin' avx512, intel?!*/ || !defined(__POPCNT__) /*|| !defined(__BMI2__)*/
#   error
#endif

typedef unsigned char byte; // none
typedef unsigned short ushort; // word
// typedef unsigned int uint; // longword/doubleword
typedef unsigned long ulong; // quadword
typedef unsigned long uintptr; // void* // TODO: replace void* in collections with uintptr
typedef __int128 octaword;
typedef unsigned __int128 uoctaword;
typedef unsigned char ufast8;
typedef unsigned int ufast16;
typedef unsigned int ufast32;
typedef unsigned long ufast64;

#define PROGRAM_NAME "Klenalo"
#define PROGRAM_VERSION 1

// everything (function return types, function parameter type, struct field type) that isn't marked with nullable is considered to be non-null
#define nullable _Nullable

// everywhere in the project time related stuff is in milliseconds unless otherwise stated

// if argument of particular function is like ..., bool cond1OrCond2, ... then the logic would be to evaluate either the cond1 or cond2 in the fallowing fashion: cond1OrCond2=true -> cond1, cond1OrCond2=false -> cond2 and vice versa; for the use with if-else

#define min(x, y) ((x) < (y) ? (x) : (y))
#define max(x, y) ((x) > (y) ? (x) : (y))
#define boolToStr(x) ((x) ? "true" : "false")
#define xalloca(x) (void*) (byte[x]) {0}
#define xalloca2(x) __builtin_alloca(x)
#define unusedVariableBuffer(x) (x[1]) {0} // or just &(x) {0}
#define anonVar(x) (typeof(x)[1]) {x}
#define USED(x) ((void) (x))
#define STUB USED(0)
#define swapValues(x, y) {x ^= y; y ^= x; x ^= y;}
#define staticAssert(x) static_assert(x)
#define atomic _Atomic
#define xfallthrough [[fallthrough]];
#define xpacked [[gnu::packed]]
#define arraySize(x) (sizeof(x) / sizeof x[0])
#define inRange(x, c, y) c >= x && c <= y
#define unconst(x) *((typeof_unqual(x)*) &(x))
#define offsetof(x, y) __builtin_offsetof(x, y)
#define export [[gnu::visibility("default")]]
#define xnoinline [[clang::noinline]]
#define xinline [[clang::always_inline]] inline
#define popcount(x) __builtin_popcount(x)
#define typed(x, ...) x // typed(Collection*, Type*) = typed(Collection*, Key*, Value*) = declares a collection/container Collection contains a set of objects/key-values with type Type
#define bswap(x) _Generic((x), \
    short: __builtin_bswap16, unsigned short: __builtin_bswap16, \
    int: __builtin_bswap32, unsigned int: __builtin_bswap32, \
    long: __builtin_bswap64, unsigned long: __builtin_bswap64)(x)
#define xused [[gnu::used]]
#define leaky(x) {__lsan_disable(); x __lsan_enable();}
#define mayAlias __attribute__((__may_alias__)) // doesn't work with modern syntax
#define checkSetFlag(x, y) ((x & y) == y) // or multiple ORed together flags at once
#define setFlag(x, y) x |= y // same
#define unsetFlag(x, y) x &= ~y // same
#define xdeprecated [[deprecated]]

// or just xmemcpy(x, &(typeof(*x)) {__VA_ARGS__}, sizeof *x); in case this is a mess
#define assignToStructWithConsts(x, ...) { \
    struct _S {byte _[sizeof(typeof(*x))];}; \
    staticAssert(sizeof(struct _S) == sizeof(typeof(*x))); \
    *((struct _S* restrict) x) = *(struct _S* restrict) &(typeof(*x)) {__VA_ARGS__}; \
} // struct __ANY_STRUCT_TYPE_* const var = xmalloc(sizeof *var); if that struct contains const qualified fields; x is var (pointer to that struct)

staticAssert(sizeof(char) == 1 & sizeof(bool) == 1 & sizeof(short) == 2 & sizeof(int) == 4 & sizeof(long) == 8 & sizeof(long long) == 8 & sizeof(void*) == 8);

void assert(bool condition);
int xrand(int min, int max); // general pseudorandom

typedef void (* Deallocator)(void* restrict);

typedef void* (* Duplicator)(const void* restrict);

typedef enum : int /* not char for compatibility with stdlib's bsearch and qsort */ { // means: the first argument is [less, equal or greater] than the second one
    COMPARED_LESS = -1,
    COMPARED_EQUAL = 0,
    COMPARED_GREATER = 1
} Compared;

typedef Compared (* Comparator)(const void* restrict, const void* restrict); // a=first < b=second : negative, a = b : zero, a > b : positive; the parameters are actually meant to be void** - they're pointers to the values (which are pointers to smth too), left as single pointers for compatibility standard library; the first argument is always a pointer to the next value in the container (iterated) and the second one is the value supplied as the key (use &(<arg>) to put a pointer to it)

void syslog(int priority, const char* format, ...); // NOLINT(*-redundant-declaration, *-inconsistent-declaration-parameter-name)
#define log(x, y) syslog(7, x, y) // LOG_DEBUG

typedef enum {
    PRINT_MEMORY_MODE_DEC,
    PRINT_MEMORY_MODE_HEX,
    PRINT_MEMORY_MODE_HEXDUMP,
    PRINT_MEMORY_MODE_BINARY,
    PRINT_MEMORY_MODE_HEX_STR,
    PRINT_MEMORY_MODE_STR,
    PRINT_MEMORY_MODE_IPV6,
    PRINT_MEMORY_MODE_TRY_STR_HEX_FALLBACK
} PrintMemoryMode;
void printMemory(const void* restrict memory, int size, PrintMemoryMode mode, bool newline);

ulong hashValue(const void* restrict value, int size); // fast collision-resistant general purpose hash function (xxhash64)
inline ulong hashLong(const ulong value) { return hashValue(&value, sizeof(value)); } // byte/char, (u)short, (u)int cast to long automatically (compiler just takes lower bytes registers of the main 8 bytes register)
#define hashPrimitive(x) hashLong((ulong) x)

ulong currentTimeMillis();

int printf(const char* restrict format, ...);
int puts(const char* s);
int putchar(int c);

// TODO: update the copyright as the project was started in 2025

void* malloc(ulong size); // assume returns nonnull as there's plenty of virtual memory in modern systems
void* calloc(ulong num, ulong size); // TODO: assert *allocs
void* realloc(void* ptr, ulong size);
void free(void* ptr);

void* memset(void* s, int c, ulong n);
void* memmove(void* dest, const void* src, ulong n);
void* memcpy(void* restrict dest, const void* restrict src, ulong n);
int memcmp(const void* s1, const void* s2, ulong n);
inline bool equals(const void* const a, const void* const b, const ulong size) { return !memcmp(a, b, size); }

char* strncpy(char* restrict dest, const char* restrict src, ulong n);

// #include <sanitizer/common_interface_defs.h>
void __lsan_disable();
void __lsan_enable();

// TODO: rename vecANY* to VecANY* (starts with uppercase) so to mark them as objects and to distinguish from primitives
typedef byte vec16ub [[gnu::vector_size(16), gnu::aligned(1)]]; // octaword unaligned xmm (sse) vector[1-16] of 16 bytes represented just as bytes
typedef short vec16uw [[gnu::vector_size(16), gnu::aligned(1)]]; // vector[1-8] of 8 packed words (shorts)
typedef int vec16ul [[gnu::vector_size(16), gnu::aligned(1)]]; // vector[1-4] of 4 packed longwords (ints)
typedef long vec16uq [[gnu::vector_size(16), gnu::aligned(1)]]; // vector[1-2] of 2 packed quadwords (longs)

typedef byte vec32ub [[gnu::vector_size(32), gnu::aligned(1)]]; // hexadecaword ymm (avx2)

typedef byte vec64ub [[gnu::vector_size(64), gnu::aligned(1)]]; // duotrigintaword zmm (avx512)

bool compareXmmVectors(vec16uq vec1, vec16uq vec2);

void runPeriodically(
    ulong* restrict lastRunMillis,
    int periodMillis,
    void (* action)(void)
);

void xsleep(ulong millis);

// ReSharper disable once CppUnusedIncludeDirective
#include <iso646.h>
#include <x86intrin.h>
