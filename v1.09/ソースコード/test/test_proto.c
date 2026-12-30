// test_proto.c - host test for proto.c   gcc -I../src test_proto.c ../src/proto.c
#include <stdio.h>
#include <string.h>
#include "proto.h"

static int fails = 0;
#define CHECK(c, msg) do { if (c) printf("ok  : %s\n", msg); else { printf("FAIL: %s\n", msg); fails++; } } while (0)

static uint8_t got[16][16];
static int got_len[16];
static int ngot = 0;
static void cb(void *ctx, const uint8_t *p, int n) {
    (void)ctx;
    if (ngot < 16) { memcpy(got[ngot], p, (size_t)n); got_len[ngot++] = n; }
}

int main(void) {
    proto_rx_t r; proto_rx_init(&r);

    // F2A Keyer の同期応答 (9 byte) を 2 回に分けて + WPM + ゴミ + キー
    uint8_t a[] = {0xE1, 0, 0, 0, 0, 0x12, 0x34};
    uint8_t b[] = {0x56, 0x78, 0xE2, 25, 0x7F, 0x01, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0xE6};
    proto_feed(&r, a, sizeof a, cb, NULL);
    CHECK(ngot == 0, "partial sync response is held");
    proto_feed(&r, b, sizeof b, cb, NULL);
    CHECK(ngot == 4, "sync + wpm + key + hello parsed (unknown byte skipped)");
    CHECK(got_len[0] == 9 && got[0][0] == 0xE1 && got[0][8] == 0x78, "sync response intact");
    CHECK(got_len[1] == 2 && got[1][1] == 25, "wpm 25");
    CHECK(got_len[2] == 10 && got[2][0] == 0x01, "app key on");
    CHECK(got_len[3] == 1 && got[3][0] == 0xE6, "hello");

    // SysEx round trip through USB-MIDI event packets
    uint8_t pkt[10] = {0x01, 0x01, 0x00, 0x00, 0x01, 0x8B, 0xF0, 0xF7, 0x80, 0xFF};
    uint8_t sx[64]; int sl = proto_sysex_encode(pkt, 10, sx);
    CHECK(sl == 25 && sx[0] == 0xF0 && sx[sl - 1] == 0xF7, "sysex length 25 (F0 7D 46 4C + 20 nibbles + F7)");
    int ok7 = 1; for (int i = 1; i < sl - 1; i++) if (sx[i] & 0x80) ok7 = 0;
    CHECK(ok7, "sysex body is 7-bit clean");
    uint8_t ev[64]; int ne = midi_sysex_to_events(sx, sl, ev);
    CHECK(ne == 9, "25 sysex bytes -> 9 USB-MIDI events");
    CHECK((ev[4 * (ne - 1)] & 0x0F) == 0x05, "last event is CIN 5 (end with 1 byte)");

    sysex_rx_t s; sysex_rx_init(&s);
    uint8_t out[16]; int n = 0;
    for (int e = 0; e < ne; e++) {
        uint8_t mb[3]; int k = midi_event_bytes(ev + 4 * e, mb);
        for (int i = 0; i < k; i++) { int r2 = sysex_rx_byte(&s, mb[i], out); if (r2) n = r2; }
    }
    CHECK(n == 10 && memcmp(out, pkt, 10) == 0, "sysex decode gives the original packet");

    // other SysEx (different ID) is ignored
    uint8_t other[] = {0xF0, 0x7E, 0x00, 0x06, 0x01, 0xF7};
    n = 0; for (unsigned i = 0; i < sizeof other; i++) { int r2 = sysex_rx_byte(&s, other[i], out); if (r2) n = r2; }
    CHECK(n == 0, "universal sysex is ignored");

    // each length 1..4 ends with the right CIN
    for (int L = 1; L <= 4; L++) {
        uint8_t p1[4] = {0xE6, 0xE4, 0x01, 0x02};
        sl = proto_sysex_encode(p1, L, sx);
        ne = midi_sysex_to_events(sx, sl, ev);
        sysex_rx_init(&s); n = 0;
        for (int e = 0; e < ne; e++) {
            uint8_t mb[3]; int k = midi_event_bytes(ev + 4 * e, mb);
            for (int i = 0; i < k; i++) { int r2 = sysex_rx_byte(&s, mb[i], out); if (r2) n = r2; }
        }
        char m[64]; snprintf(m, sizeof m, "round trip of a %d byte packet", L);
        CHECK(n == L && memcmp(out, p1, (size_t)L) == 0, m);
    }

    printf(fails ? "\n%d FAILED\n" : "\nALL PASSED\n", fails);
    return fails != 0;
}
