#pragma once
/* Streaming parser for Flipper .sub RAW files. Pure C (no Furi/SDK includes) so it
 * can be unit-tested on the host: tests/run.sh
 *
 * Feed the file in chunks of any size. Header lines are collected (only
 * "Frequency:" is used); the numbers after "RAW_Data:" are parsed on the fly and
 * never buffered, so even a very long RAW line needs no memory. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define SUB_DEFAULT_FREQ_HZ 433920000U

typedef struct {
    char     hdr[64]; /* current header line (truncated; "Frequency: N" is short) */
    uint16_t hdr_pos;
    bool     in_raw;
    bool     neg;
    bool     has_digit;
    int32_t  val;
    uint32_t freq_hz; /* from the "Frequency:" line, default 433.92 MHz */
} SubParseCtx;

void sub_parse_init(SubParseCtx* p);

/* Parse n bytes. Pulses are appended to out[*len]. Returns false as soon as out
 * is full (max entries); the caller should stop reading the file then. */
bool sub_parse_feed(
    SubParseCtx* p,
    const char*  data,
    size_t       n,
    int32_t*     out,
    uint16_t*    len,
    uint16_t     max);

/* Call once at end of file: flushes a number that has no trailing newline. */
void sub_parse_finish(SubParseCtx* p, int32_t* out, uint16_t* len, uint16_t max);
