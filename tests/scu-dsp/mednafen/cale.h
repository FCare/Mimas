// Ce que le code du DSP de Mednafen attend du reste de l'émulateur, réduit au nécessaire.
#ifndef CALE_H
#define CALE_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
typedef uint8_t uint8; typedef uint16_t uint16; typedef uint32_t uint32; typedef uint64_t uint64;
typedef int8_t int8; typedef int16_t int16; typedef int32_t int32; typedef int64_t int64;
typedef int32 sscpu_timestamp_t;
#define INLINE inline __attribute__((always_inline))
#define NO_INLINE __attribute__((noinline))
#define NO_CLONE
#define MDFN_HIDE
#define MDFN_COLD
#define MDFN_LIKELY(x) (x)
#define MDFN_UNLIKELY(x) (x)
#define SIZEOF_VOID_P 8
#define sign_x_to_s32(n, v) ((int32)((uint32)(v) << (32 - (n))) >> (32 - (n)))
#define SS_DBG(...) ((void)0)
static inline uint32 MDFN_bswap32(uint32 v) { return __builtin_bswap32(v); }
enum { SCU_INT_DSP = 5 };
namespace MDFN_IEN_SS { void SCU_SetInt(unsigned which, bool active); }
#endif
