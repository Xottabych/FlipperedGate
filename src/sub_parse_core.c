#include "sub_parse_core.h"
#include <string.h>
#include <stdlib.h>

void sub_parse_init(SubParseCtx* p) {
    memset(p, 0, sizeof(*p));
    p->freq_hz = SUB_DEFAULT_FREQ_HZ;
}

/* Store the number being built (if any) and reset the number state.
 * Returns false when out is full. */
static bool flush_number(SubParseCtx* p, int32_t* out, uint16_t* len, uint16_t max) {
    bool ok = true;
    if(p->has_digit) {
        if(*len < max) {
            out[(*len)++] = p->neg ? -p->val : p->val;
        } else {
            ok = false;
        }
    }
    p->has_digit = false;
    p->neg       = false;
    p->val       = 0;
    return ok;
}

bool sub_parse_feed(
    SubParseCtx* p,
    const char*  data,
    size_t       n,
    int32_t*     out,
    uint16_t*    len,
    uint16_t     max) {
    for(size_t i = 0; i < n; i++) {
        char c = data[i];

        if(!p->in_raw) {
            if(c == '\n' || c == '\r') {
                p->hdr[p->hdr_pos] = '\0';
                if(strncmp(p->hdr, "Frequency:", 10) == 0) {
                    p->freq_hz = (uint32_t)strtoul(p->hdr + 10, NULL, 10);
                }
                p->hdr_pos = 0;
            } else {
                if(p->hdr_pos < sizeof(p->hdr) - 1) p->hdr[p->hdr_pos++] = c;
                /* Switch to streaming mode the moment the 9-char prefix matches */
                if(p->hdr_pos == 9 && strncmp(p->hdr, "RAW_Data:", 9) == 0) {
                    p->in_raw    = true;
                    p->has_digit = false;
                    p->neg       = false;
                    p->val       = 0;
                    p->hdr_pos   = 0;
                }
            }
        } else if(c == '\n' || c == '\r') {
            bool ok    = flush_number(p, out, len, max);
            p->in_raw  = false;
            p->hdr_pos = 0;
            if(!ok) return false;
        } else if(c == '-') {
            if(!p->has_digit) p->neg = true;
        } else if(c >= '0' && c <= '9') {
            /* saturate instead of overflowing on a corrupt file */
            if(p->val > (INT32_MAX - 9) / 10) {
                p->val = INT32_MAX;
            } else {
                p->val = p->val * 10 + (int32_t)(c - '0');
            }
            p->has_digit = true;
        } else if(c == ' ' || c == '\t') {
            if(!flush_number(p, out, len, max)) return false;
        }
    }
    return *len < max;
}

void sub_parse_finish(SubParseCtx* p, int32_t* out, uint16_t* len, uint16_t max) {
    if(p->in_raw) flush_number(p, out, len, max);
}
