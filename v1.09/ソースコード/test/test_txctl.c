// gcc -O2 -Wall -Wextra -I../src ../src/txctl.c test_txctl.c -o tt && ./tt
#include <stdio.h>
#include "txctl.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok  : %s\n", msg); } while (0)

int main(void) {
    txctl_t c; bool tone, ptt;
    uint32_t t = 5000;

    // AUTO, lead 40 ms, hang 600 ms: key 100 ms
    txctl_init(&c, PTT_AUTO, 40, 600, 180000);
    int ptt_on_at = -1, tone_on_at = -1, tone_off_at = -1, ptt_off_at = -1;
    bool lp = false, lt = false;
    for (int i = 0; i < 1500; i++, t++) {
        bool key = (i >= 10 && i < 110);
        txctl_tick(&c, key, false, t, &tone, &ptt);
        if (ptt && !lp) ptt_on_at = i;
        if (!ptt && lp) ptt_off_at = i;
        if (tone && !lt) tone_on_at = i;
        if (!tone && lt) tone_off_at = i;
        lp = ptt; lt = tone;
    }
    printf("ptt on %d, tone on %d, tone off %d, ptt off %d\n", ptt_on_at, tone_on_at, tone_off_at, ptt_off_at);
    CHECK(ptt_on_at == 10, "PTT asserts immediately on key down");
    CHECK(tone_on_at == 50, "tone starts after the 40 ms lead");
    CHECK(tone_off_at - tone_on_at == 100, "tone length equals key length (100 ms)");
    CHECK(ptt_off_at - tone_off_at >= 599 && ptt_off_at - tone_off_at <= 600, "PTT drops 600 ms (+-1) after the last tone");

    // OFF (VOX): no PTT, no delay
    txctl_init(&c, PTT_OFF, 40, 600, 0);
    txctl_tick(&c, true, false, t++, &tone, &ptt);
    CHECK(tone && !ptt, "VOX mode: tone follows key at once, PTT never asserted");

    // MANUAL
    txctl_init(&c, PTT_MANUAL, 40, 600, 0);
    txctl_tick(&c, false, true, t++, &tone, &ptt);
    CHECK(ptt && !tone, "manual mode: PTT follows the app request");

    // time-out: manual PTT stuck for 2 s with TOT 1 s
    txctl_init(&c, PTT_AUTO, 0, 600, 1000);
    int dropped = -1;
    for (int i = 0; i < 2000; i++, t++) {
        txctl_tick(&c, false, true, t, &tone, &ptt);
        if (!ptt && dropped < 0) dropped = i;
    }
    printf("TOT dropped at %d\n", dropped);
    CHECK(dropped == 1000, "time-out drops PTT after 1000 ms");
    txctl_tick(&c, false, false, t++, &tone, &ptt);
    txctl_tick(&c, true, false, t++, &tone, &ptt);
    CHECK(ptt, "after releasing, keying works again");

    printf(fails ? "\n%d FAILED\n" : "\nALL PASSED\n", fails);
    return fails != 0;
}
