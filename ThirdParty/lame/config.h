/* config.h for building the LAME 3.100 MP3 encoder library with CMake
   (Windows / MSVC, Linux, macOS). Only the encoder is built (no mpglib decoder, no NASM). */
#ifndef UZ_LAME_CONFIG_H
#define UZ_LAME_CONFIG_H

#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PROTOTYPES 1
#define USE_FAST_LOG 1
#define PACKAGE "lame"
#define LAME_LIBRARY_BUILD 1

#define SIZEOF_DOUBLE 8
#define SIZEOF_FLOAT 4
#define SIZEOF_INT 4
#define SIZEOF_SHORT 2
#define SIZEOF_UNSIGNED_INT 4
#define SIZEOF_UNSIGNED_SHORT 2

#include <stdint.h>
typedef long double ieee854_float80_t;
typedef double ieee754_float64_t;
typedef float ieee754_float32_t;

#if defined(_MSC_VER)
#pragma warning(disable : 4244 4305 4267 4018 4996)
#endif

#endif
