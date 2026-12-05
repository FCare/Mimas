// Ce que le 68000 de Mednafen (src/hw_cpu/m68k) attend du reste de Mednafen, réduit au nécessaire.
#ifndef BANC_MEDNAFEN_H
#define BANC_MEDNAFEN_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <algorithm>
typedef uint8_t uint8; typedef uint16_t uint16; typedef uint32_t uint32; typedef uint64_t uint64;
typedef int8_t int8; typedef int16_t int16; typedef int32_t int32; typedef int64_t int64;
#define INLINE inline __attribute__((always_inline))
#define NO_INLINE __attribute__((noinline))
#define MDFN_COLD
#define MDFN_HOT
#define MDFN_FASTCALL
#define MDFN_NOWARN_UNUSED __attribute__((unused))
#define MDFN_LIKELY(x) __builtin_expect(!!(x), 1)
#define MDFN_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define MDFN_FORMATSTR(a, b, c)
#define MDFN_WARN_UNUSED_RESULT
#define MDFN_HIDE
#define sign_x_to_s32(n, v) ((int32)((uint32)(v) << (32 - (n))) >> (32 - (n)))
#define _(s) (s)
namespace Mednafen {
// Sauvegardes d'état : sans objet ici, les appels sont vidés.
struct StateMem;
struct SFORMAT { int vide; };
#define SFVAR(...) { 0 }
#define SFPTR32(...) { 0 }
#define SFEND { 0 }
static inline bool MDFNSS_StateAction(StateMem*, const unsigned, const bool, const SFORMAT*, const char*, const bool = false) { return true; }
struct MDFN_Error { MDFN_Error(int, const char*, ...) {} };
static inline uint32 MDFN_de32lsb(const uint8* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32)p[3] << 24; }
static inline void MDFN_en32lsb(uint8* p, uint32 v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static inline unsigned MDFN_lzcount32(uint32 v) { return v ? __builtin_clz(v) : 32; }
static inline unsigned MDFN_tzcount16(uint16 v) { return v ? __builtin_ctz(v) : 16; }
static inline unsigned MDFN_tzcount32(uint32 v) { return v ? __builtin_ctz(v) : 32; }
template<typename T> static inline T MDFN_bswap16(T v) { return __builtin_bswap16(v); }
}
#endif
