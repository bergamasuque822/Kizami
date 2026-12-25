/* Kizami: 手書きの最小設定。エンコードだけを使う */
#pragma once
#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PROTOTYPES 1
#define PACKAGE "lame"
#define VERSION "3.100"
#define TAKEHIRO_IEEE754_HACK 1
#define USE_FAST_LOG 1
#include <stdint.h>
typedef float ieee754_float32_t;
typedef double ieee754_float64_t;
