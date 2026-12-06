#include "keeloq.h"
#include "keeloq_keys.h"
#include <string.h>

/* ── KeeLoq NLF and bit helpers ──────────────────────────────────────────── */

#define KEELOQ_NLF 0x3A5C742EUL
/* No cast: `key` is 64-bit, a 32-bit cast here would drop its upper half. */
#define KL_BIT(x, n) (((x) >> (n)) & 1u)
#define KL_G5(x, a, b, c, d, e) \
    (KL_BIT(x, a) + KL_BIT(x, b) * 2 + KL_BIT(x, c) * 4 + KL_BIT(x, d) * 8 + KL_BIT(x, e) * 16)

/* ── Core decrypt (identical to the firmware, 528 rounds) ────────────────── */

uint32_t keeloq_decrypt(uint32_t data, uint64_t key) {
    uint32_t x = data;
    for(uint32_t r = 0; r < 528; r++) {
        x = (x << 1) ^ KL_BIT(x, 31) ^ KL_BIT(x, 15) ^ (uint32_t)KL_BIT(key, (15 - r) & 63) ^
            KL_BIT(KEELOQ_NLF, KL_G5(x, 0, 8, 19, 25, 30));
    }
    return x;
}

/* ── Learning algorithms ─────────────────────────────────────────────────── */

static uint64_t kl_learn_normal(uint32_t serial, uint64_t seed) {
    uint32_t data = (serial & 0x0FFFFFFF) | 0x20000000u;
    uint32_t k1   = keeloq_decrypt(data, seed);
    data          = (serial & 0x0FFFFFFF) | 0x60000000u;
    uint32_t k2   = keeloq_decrypt(data, seed);
    return ((uint64_t)k2 << 32) | k1;
}

static uint64_t kl_learn_magic_xor1(uint32_t serial, uint64_t seed) {
    uint32_t s = serial & 0x0FFFFFFF;
    return (((uint64_t)s << 32) | s) ^ seed;
}

static uint64_t kl_learn_magic_serial1(uint32_t serial, uint64_t seed) {
    return (seed & 0xFFFFFFFF) | ((uint64_t)serial << 40) |
           ((uint64_t)(((serial & 0xFF) + ((serial >> 8) & 0xFF)) & 0xFF) << 32);
}

/* ── Verification (same rule as the firmware's check_decrypt) ───────────── */

/* The decrypted word is 0xBSSSCCCC: button, discrimination bits, counter. It is
 * accepted when the button matches the fix part and the low 8 discrimination
 * bits equal the low 8 bits of the serial (or are zero, as on some HCS chips). */
static bool kl_check(uint32_t plain, uint8_t btn, uint8_t end_serial, uint16_t* cnt_out) {
    if((plain >> 28) != btn) return false;
    uint8_t disc = (uint8_t)(plain >> 16);
    if(disc != end_serial && disc != 0) return false;
    *cnt_out = (uint16_t)plain;
    return true;
}

/* ── Frame extraction from a timing buffer ──────────────────────────────── */

#define KL_TE_SHORT 400U
#define KL_TE_LONG  800U
#define KL_TE_DELTA 140U
#define KL_GAP      (KL_TE_SHORT * 10U) /* gap between preamble and data */
#define KL_BITS     64U                 /* hop + fix; the 2 status bits are not needed */
#define KL_MIN_PREAMBLE_MARKS 3         /* short marks required before the gap */

static inline bool kl_near(uint32_t d, uint32_t ref, uint32_t delta) {
    return (d > ref ? d - ref : ref - d) < delta;
}
static inline uint32_t kl_mark(int32_t v) {
    return v > 0 ? (uint32_t)v : 0u;
}
static inline uint32_t kl_space(int32_t v) {
    return v < 0 ? (uint32_t)(-v) : 0u;
}

/* Read 64 data bits that start at buf[i] (a mark). LSB first, so the first bit
 * received is bit 0 of the result; hop is the low word, fix the high word. */
static bool kl_read_bits(const int32_t* buf, uint16_t len, uint16_t i, uint64_t* out) {
    uint64_t acc = 0;
    for(uint32_t k = 0; k < KL_BITS; k++, i += 2) {
        if(i + 1 >= len) return false;
        uint32_t m = kl_mark(buf[i]);
        uint32_t s = kl_space(buf[i + 1]);
        if(kl_near(m, KL_TE_SHORT, KL_TE_DELTA) && kl_near(s, KL_TE_LONG, KL_TE_DELTA * 2)) {
            acc |= (uint64_t)1 << k; /* 1: short mark, long space */
        } else if(kl_near(m, KL_TE_LONG, KL_TE_DELTA * 2) && kl_near(s, KL_TE_SHORT, KL_TE_DELTA)) {
            /* 0: long mark, short space */
        } else {
            return false;
        }
    }
    *out = acc;
    return true;
}

/* Look for: at least 3 short marks separated by short spaces, then a space of
 * ~10*Te, then 64 valid bits. A capture often starts in the middle of the
 * preamble or holds several repeats of the frame, so every gap is tried. */
static bool kl_extract_frame(const int32_t* buf, uint16_t len, uint32_t* hop, uint32_t* fix) {
    for(uint16_t g = 2 * KL_MIN_PREAMBLE_MARKS - 1; g + 1 < len; g++) {
        if(!kl_near(kl_space(buf[g]), KL_GAP, KL_TE_DELTA * 10)) continue;

        /* marks at g-1, g-3, g-5; short spaces at g-2, g-4 */
        bool preamble = true;
        for(uint16_t j = 0; j < KL_MIN_PREAMBLE_MARKS; j++) {
            if(!kl_near(kl_mark(buf[g - 1 - 2 * j]), KL_TE_SHORT, KL_TE_DELTA)) preamble = false;
            if(j + 1 < KL_MIN_PREAMBLE_MARKS &&
               !kl_near(kl_space(buf[g - 2 - 2 * j]), KL_TE_SHORT, KL_TE_DELTA))
                preamble = false;
        }
        if(!preamble) continue;

        uint64_t bits;
        if(kl_read_bits(buf, len, g + 1, &bits)) {
            *hop = (uint32_t)bits;
            *fix = (uint32_t)(bits >> 32);
            return true;
        }
    }
    return false;
}

/* ── Public API ─────────────────────────────────────────────────────────── */

bool keeloq_try_decode(const int32_t* buf, uint16_t len, KeeLoqResult* out) {
    /* Zero every field up front so callers never read stack garbage. */
    memset(out, 0, sizeof(*out));

    uint32_t hop, fix;
    if(!kl_extract_frame(buf, len, &hop, &fix)) return false;

    out->frame  = true;
    out->hop    = hop;
    out->fix    = fix;
    out->serial = fix & 0x0FFFFFFFu;
    out->btn    = (uint8_t)(fix >> 28);

    uint8_t end_serial = (uint8_t)(fix & 0xFF);

    for(uint8_t k = 0; k < kl_keys_count; k++) {
        uint64_t remote_key;
        switch(kl_keys[k].type) {
        case KL_SIMPLE:
            remote_key = kl_keys[k].seed;
            break;
        case KL_NORMAL:
            remote_key = kl_learn_normal(out->serial, kl_keys[k].seed);
            break;
        case KL_MAGIC_XOR1:
            remote_key = kl_learn_magic_xor1(out->serial, kl_keys[k].seed);
            break;
        case KL_MAGIC_SER1:
            remote_key = kl_learn_magic_serial1(out->serial, kl_keys[k].seed);
            break;
        default:
            continue;
        }
        uint16_t cnt;
        if(kl_check(keeloq_decrypt(hop, remote_key), out->btn, end_serial, &cnt)) {
            out->decoded  = true;
            out->mfr_name = kl_keys[k].name;
            out->cnt      = cnt;
            return true;
        }
    }
    return false; /* frame extracted OK but no key matched */
}
