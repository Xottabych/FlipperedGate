#pragma once
/* Pure C (no Furi/SDK includes) so it can be unit-tested on the host: tests/run.sh */
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    /* Set when a KeeLoq frame (preamble + 4 ms gap + 64 PWM bits) was found */
    bool     frame;
    /* Valid when `frame` is set (no key needed) */
    uint32_t hop;     /* 32-bit hopping code (encrypted) */
    uint32_t fix;     /* 32-bit fixed code */
    uint32_t serial;  /* 28-bit serial number (plaintext) */
    uint8_t  btn;     /* 4-bit button code (plaintext) */
    /* Valid only if a manufacturer key matched */
    bool     decoded;
    const char* mfr_name;
    uint16_t cnt;     /* 16-bit sync counter */
} KeeLoqResult;

/* KeeLoq block decrypt, 528 rounds. Same algorithm as the firmware's
 * subghz_protocol_keeloq_common_decrypt (lib/subghz/protocols/keeloq_common.c). */
uint32_t keeloq_decrypt(uint32_t data, uint64_t key);

/* Find a KeeLoq frame in a raw timing buffer (+ = mark, - = space, in µs) and
 * try the known manufacturer keys on it. Frame detection follows the firmware
 * decoder (lib/subghz/protocols/keeloq.c): Te = 400 µs, >= 3 short pulses, a
 * ~4 ms gap, then 64 bits where 1 = short mark + long space, 0 = long mark +
 * short space, least significant bit first.
 * Always zeroes *out. Sets out->frame/hop/fix/serial/btn when a frame is found.
 * Returns true only if a known key matched (out->decoded). */
bool keeloq_try_decode(const int32_t* buf, uint16_t len, KeeLoqResult* out);
