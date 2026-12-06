/* Host test for src/keeloq.c. Run: tests/run.sh
 *
 * The reference encrypt and the frame builder below are copied from the Flipper
 * firmware (1.5.1): lib/subghz/protocols/keeloq_common.c (encrypt) and
 * lib/subghz/protocols/keeloq.c (the encoder that lays out the frame). They are
 * deliberately independent of the code under test. */
#include "../src/keeloq.h"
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

/* ── Reference (firmware) encrypt ────────────────────────────────────────── */

#define NLF 0x3A5C742EUL
#define bit(x, n) (((x) >> (n)) & 1)
#define g5(x, a, b, c, d, e) \
    (bit(x, a) + bit(x, b) * 2 + bit(x, c) * 4 + bit(x, d) * 8 + bit(x, e) * 16)

static uint32_t ref_encrypt(uint32_t data, uint64_t key) {
    uint32_t x = data, r;
    for(r = 0; r < 528; r++)
        x = (x >> 1) ^ ((bit(x, 0) ^ bit(x, 16) ^ (uint32_t)bit(key, r & 63) ^
                         bit(NLF, g5(x, 1, 9, 20, 26, 31)))
                        << 31);
    return x;
}

/* ── Frame builder (firmware encoder layout, Te = 400 µs) ───────────────── */

#define TE 400
static int put(int32_t* b, int n, int32_t mark_us, int32_t space_us) {
    b[n++] = mark_us;
    b[n++] = -space_us;
    return n;
}

/* 11 x (Te,Te), (Te, 10Te), 64 PWM bits LSB first, 1 status pair, end pair */
static int build_frame(int32_t* b, int n, uint32_t hop, uint32_t fix) {
    for(int i = 0; i < 11; i++) n = put(b, n, TE, TE);
    n = put(b, n, TE, 10 * TE);
    uint64_t data = ((uint64_t)fix << 32) | hop;
    for(int k = 0; k < 64; k++) {
        n = bit(data, k) ? put(b, n, TE, 2 * TE) : put(b, n, 2 * TE, TE);
    }
    n = put(b, n, TE, 2 * TE);  /* status */
    n = put(b, n, TE, 40 * TE); /* end */
    return n;
}

static uint32_t make_hop(uint32_t serial, uint8_t btn, uint16_t cnt, uint64_t key) {
    uint32_t plain = ((uint32_t)btn << 28) | ((serial & 0x3FF) << 16) | cnt;
    return ref_encrypt(plain, key);
}

/* ── Tests ───────────────────────────────────────────────────────────────── */

static void test_decrypt_roundtrip(void) {
    uint64_t s = 88172645463325252ULL; /* xorshift64 */
    int bad = 0;
    for(int i = 0; i < 2000; i++) {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        uint64_t key = s;
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        uint32_t data = (uint32_t)s;
        if(keeloq_decrypt(ref_encrypt(data, key), key) != data) bad++;
    }
    CHECK(bad == 0, "decrypt(encrypt(x)) != x for %d of 2000 vectors", bad);
}

static void test_demo_key_frame(void) {
    static int32_t buf[512];
    const uint32_t serial = 0x0123456;
    const uint8_t  btn    = 2;
    const uint16_t cnt    = 0x0A5C;
    uint32_t hop = make_hop(serial, btn, cnt, 0); /* HCS demo key = 0 */
    uint32_t fix = ((uint32_t)btn << 28) | serial;
    int n = build_frame(buf, 0, hop, fix);

    KeeLoqResult r;
    bool ok = keeloq_try_decode(buf, (uint16_t)n, &r);
    CHECK(ok, "demo-key frame was not decoded");
    CHECK(r.frame, "frame not found");
    CHECK(r.hop == hop && r.fix == fix, "hop/fix mismatch %08X %08X", r.hop, r.fix);
    CHECK(r.serial == serial, "serial %07X != %07X", r.serial, serial);
    CHECK(r.btn == btn, "btn %u != %u", r.btn, btn);
    CHECK(r.decoded && r.cnt == cnt, "cnt %04X != %04X", r.cnt, cnt);
    CHECK(r.mfr_name && strcmp(r.mfr_name, "HCS-Demo") == 0, "manufacturer name");
}

static void test_unknown_key_still_extracts_frame(void) {
    static int32_t buf[512];
    const uint32_t serial = 0x0ABCDEF;
    uint32_t hop = make_hop(serial, 5, 100, 0x1122334455667788ULL);
    uint32_t fix = (5u << 28) | serial;
    int n = build_frame(buf, 0, hop, fix);

    KeeLoqResult r;
    bool ok = keeloq_try_decode(buf, (uint16_t)n, &r);
    CHECK(!ok && !r.decoded, "unknown key must not decode");
    CHECK(r.frame && r.serial == serial && r.btn == 5 && r.hop == hop,
          "frame fields must still be filled");
}

static void test_capture_starts_mid_preamble_and_on_a_space(void) {
    static int32_t full[512], buf[512];
    uint32_t hop = make_hop(0x0000042, 1, 7, 0);
    uint32_t fix = (1u << 28) | 0x0000042;
    int n = build_frame(full, 0, hop, fix);

    /* RSSI trigger fires late: first 12 edges (6 preamble pairs) are missing */
    memcpy(buf, full + 12, (size_t)(n - 12) * sizeof(int32_t));
    KeeLoqResult r;
    CHECK(keeloq_try_decode(buf, (uint16_t)(n - 12), &r), "late start: not decoded");

    /* capture begins with a stray space instead of a mark */
    buf[0] = -1234;
    memcpy(buf + 1, full, (size_t)n * sizeof(int32_t));
    CHECK(keeloq_try_decode(buf, (uint16_t)(n + 1), &r), "leading space: not decoded");
}

static void test_second_repeat_used_when_first_is_damaged(void) {
    static int32_t buf[512];
    uint32_t hop = make_hop(0x0000777, 3, 900, 0);
    uint32_t fix = (3u << 28) | 0x0000777;
    int n1 = build_frame(buf, 0, hop, fix);
    buf[40] = 3 * TE; /* ruin one data mark of the first repeat */
    int n2 = build_frame(buf, n1, hop, fix);

    KeeLoqResult r;
    CHECK(keeloq_try_decode(buf, (uint16_t)n2, &r), "repeat 2 should decode");
    CHECK(r.serial == 0x0000777 && r.cnt == 900, "wrong fields from repeat 2");
}

static void test_noise_is_not_keeloq(void) {
    static int32_t buf[512];
    uint32_t s = 12345;
    for(int i = 0; i < 400; i++) {
        s = s * 1664525u + 1013904223u;
        int32_t d = 150 + (int32_t)((s >> 16) % 3000);
        buf[i] = (i & 1) ? -d : d;
    }
    KeeLoqResult r;
    CHECK(!keeloq_try_decode(buf, 400, &r) && !r.frame, "noise was taken for a KeeLoq frame");
    CHECK(!keeloq_try_decode(buf, 0, &r) && !r.frame, "empty buffer");
}

int main(void) {
    test_decrypt_roundtrip();
    test_demo_key_frame();
    test_unknown_key_still_extracts_frame();
    test_capture_starts_mid_preamble_and_on_a_space();
    test_second_repeat_used_when_first_is_damaged();
    test_noise_is_not_keeloq();
    if(failures) {
        printf("keeloq_test: %d FAILED\n", failures);
        return 1;
    }
    printf("keeloq_test: all passed\n");
    return 0;
}
