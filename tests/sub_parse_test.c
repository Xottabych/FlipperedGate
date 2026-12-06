/* Host test for src/sub_parse_core.c. Run: tests/run.sh */
#include "../src/sub_parse_core.h"
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...)                                  \
    do {                                                  \
        if(!(cond)) {                                     \
            printf("FAIL %s:%d  ", __FILE__, __LINE__);   \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
            failures++;                                   \
        }                                                 \
    } while(0)

/* Same layout as src/file_manager.c writes (and the stock Sub-GHz app reads) */
static const char FILE_TEXT[] =
    "Filetype: Flipper SubGhz RAW File\n"
    "Version: 1\n"
    "Frequency: 868350000\n"
    "Preset: FuriHalSubGhzPresetOok650Async\n"
    "Protocol: RAW\n"
    "RAW_Data: 350 -400 800 -350\r\n"
    "RAW_Data: -1200 450\n";

static const int32_t EXPECT[] = {350, -400, 800, -350, -1200, 450};

/* Parse the whole text feeding `chunk` bytes at a time. Returns count. */
static uint16_t parse_chunked(const char* text, size_t chunk, int32_t* out, uint16_t max, uint32_t* freq) {
    SubParseCtx p;
    uint16_t    len = 0;
    sub_parse_init(&p);
    size_t total = strlen(text);
    for(size_t off = 0; off < total; off += chunk) {
        size_t n = (total - off < chunk) ? (total - off) : chunk;
        if(!sub_parse_feed(&p, text + off, n, out, &len, max)) break;
    }
    sub_parse_finish(&p, out, &len, max);
    *freq = p.freq_hz;
    return len;
}

static void test_all_chunk_sizes(void) {
    static const size_t chunks[] = {1, 2, 3, 7, 16, 64, 256, 4096};
    for(size_t c = 0; c < sizeof(chunks) / sizeof(chunks[0]); c++) {
        int32_t  out[32];
        uint32_t freq = 0;
        uint16_t n = parse_chunked(FILE_TEXT, chunks[c], out, 32, &freq);
        CHECK(n == 6, "chunk %zu: got %u pulses, want 6", chunks[c], n);
        CHECK(memcmp(out, EXPECT, sizeof(EXPECT)) == 0, "chunk %zu: pulse values differ", chunks[c]);
        CHECK(freq == 868350000U, "chunk %zu: freq %u", chunks[c], freq);
    }
}

static void test_no_trailing_newline(void) {
    int32_t  out[8];
    uint32_t freq;
    uint16_t n = parse_chunked("Frequency: 315000000\nRAW_Data: 100 -200 300", 5, out, 8, &freq);
    CHECK(n == 3 && out[0] == 100 && out[1] == -200 && out[2] == 300, "last number lost (n=%u)", n);
    CHECK(freq == 315000000U, "freq %u", freq);
}

static void test_stops_when_full(void) {
    int32_t  out[4];
    uint32_t freq;
    uint16_t n = parse_chunked(FILE_TEXT, 3, out, 4, &freq);
    CHECK(n == 4, "buffer limit: got %u, want 4", n);
    CHECK(memcmp(out, EXPECT, 4 * sizeof(int32_t)) == 0, "values before the limit differ");

    SubParseCtx p;
    uint16_t    len = 0;
    sub_parse_init(&p);
    bool more = sub_parse_feed(&p, FILE_TEXT, strlen(FILE_TEXT), out, &len, 4);
    CHECK(!more, "feed() must report a full buffer so the caller stops reading");
}

static void test_not_a_raw_file(void) {
    int32_t  out[8];
    uint32_t freq;
    /* A decoded-protocol .sub has no RAW_Data lines */
    uint16_t n = parse_chunked(
        "Filetype: Flipper SubGhz Key File\nFrequency: 433920000\nProtocol: Princeton\nBit: 24\nKey: 00 00 00 00 00 AB CD EF\n",
        8, out, 8, &freq);
    CHECK(n == 0, "key file must give 0 pulses, got %u", n);
    CHECK(freq == 433920000U, "freq %u", freq);
}

static void test_defaults_and_garbage(void) {
    int32_t  out[8];
    uint32_t freq;
    uint16_t n = parse_chunked("RAW_Data: 12 x -5 99999999999999999999\n", 4, out, 8, &freq);
    CHECK(freq == SUB_DEFAULT_FREQ_HZ, "default freq must be kept, got %u", freq);
    CHECK(n >= 2 && out[0] == 12, "first number");
    CHECK(out[1] == 5 * -1 || out[1] == -5, "negative number after junk: %d", out[1]);
}

int main(void) {
    test_all_chunk_sizes();
    test_no_trailing_newline();
    test_stops_when_full();
    test_not_a_raw_file();
    test_defaults_and_garbage();
    if(failures) {
        printf("sub_parse_test: %d FAILED\n", failures);
        return 1;
    }
    printf("sub_parse_test: all passed\n");
    return 0;
}
