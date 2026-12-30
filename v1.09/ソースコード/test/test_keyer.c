// Host unit test for keyer.c:  gcc -O2 -Wall -Wextra -I../src ../src/keyer.c test_keyer.c -o t && ./t
#include <stdio.h>
#include <string.h>
#include "keyer.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok  : %s\n", msg); } while (0)

// run keyer for `ms` with fixed paddles, write output into rle string like "60+ 60- ..."
static void run(keyer_t *k, uint32_t *t, int ms, bool dot, bool dash, char *log, size_t n) {
    static bool last = false; static uint32_t since = 0;
    for (int i = 0; i < ms; i++, (*t)++) {
        bool o = keyer_tick(k, dot, dash, *t);
        if (o != last) {
            char b[32]; snprintf(b, sizeof b, "%u%c ", (unsigned)(*t - since), last ? '+' : '-');
            strncat(log, b, n - strlen(log) - 1);
            last = o; since = *t;
        }
    }
}

int main(void) {
    keyer_t k; uint32_t t = 1000; char log[512];

    // 20 WPM -> dit 60 ms. Hold DOT for 400 ms -> dits of 60 on / 60 off
    keyer_init(&k, KM_IAMBIC_B, 20); log[0] = 0;
    run(&k, &t, 400, true, false, log, sizeof log);
    run(&k, &t, 300, false, false, log, sizeof log);
    printf("dots : %s\n", log);
    CHECK(strstr(log, "60+ 60- 60+ 60- 60+") != NULL, "iambic dits are 60 ms on / 60 ms off at 20 WPM");

    // hold DASH -> 180 on / 60 off
    keyer_init(&k, KM_IAMBIC_B, 20); log[0] = 0;
    run(&k, &t, 500, false, true, log, sizeof log);
    run(&k, &t, 400, false, false, log, sizeof log);
    printf("dahs : %s\n", log);
    CHECK(strstr(log, "180+ 60- 180+") != NULL, "dahs are 180 ms on / 60 ms off");

    // squeeze both for 100 ms then release: mode B sends dit + dah (memory), mode A only dit
    keyer_init(&k, KM_IAMBIC_B, 20); log[0] = 0;
    run(&k, &t, 30, true, false, log, sizeof log);
    run(&k, &t, 20, true, true, log, sizeof log);
    run(&k, &t, 600, false, false, log, sizeof log);
    printf("sqzB : %s\n", log);
    CHECK(strstr(log, "60+ 60- 180+") != NULL, "mode B: squeeze then release adds the opposite element");

    keyer_init(&k, KM_IAMBIC_A, 20); log[0] = 0;
    run(&k, &t, 30, true, false, log, sizeof log);
    run(&k, &t, 20, true, true, log, sizeof log);
    run(&k, &t, 600, false, false, log, sizeof log);
    printf("sqzA : %s\n", log);
    CHECK(strstr(log, "180+") == NULL, "mode A: released squeeze sends no extra dah");

    // AUTO: DASH held low (mono plug) for >3 s -> straight; then DOT passes straight through
    keyer_init(&k, KM_AUTO, 20); log[0] = 0;
    run(&k, &t, 3100, false, true, log, sizeof log);
    CHECK(keyer_is_straight(&k), "auto mode detects a mono plug after 3 s of DASH low");
    log[0] = 0;
    run(&k, &t, 37, true, true, log, sizeof log);
    run(&k, &t, 50, false, true, log, sizeof log);
    printf("strt : %s\n", log);
    CHECK(strstr(log, "37+") != NULL, "straight key passes the exact contact time (37 ms)");
    run(&k, &t, 5, false, false, log, sizeof log);
    CHECK(!keyer_is_straight(&k), "auto mode returns to paddle when DASH goes high");

    // AUTO behaves as iambic mode A (Wifi_Rig_CW DUALKEY)
    keyer_init(&k, KM_AUTO, 20); log[0] = 0;
    run(&k, &t, 30, true, false, log, sizeof log);
    run(&k, &t, 20, true, true, log, sizeof log);
    run(&k, &t, 600, false, false, log, sizeof log);
    printf("autoA: %s\n", log);
    CHECK(strstr(log, "180+") == NULL, "auto mode is iambic A (no extra dah after squeeze release)");

    // power-on with a mono plug: straight immediately, no dahs at all
    keyer_init(&k, KM_AUTO, 20); keyer_force_straight(&k);
    bool keyed = false;
    for (int i = 0; i < 500; i++) keyed |= keyer_tick(&k, false, true, t++);
    CHECK(!keyed && keyer_is_straight(&k), "force_straight: DASH held low sends nothing");

    // 99 WPM -> dit 12 ms
    keyer_init(&k, KM_IAMBIC_A, 99); log[0] = 0;
    run(&k, &t, 60, true, false, log, sizeof log);
    run(&k, &t, 40, false, false, log, sizeof log);
    printf("99wpm: %s\n", log);
    CHECK(strstr(log, "12+ 12-") != NULL, "99 WPM gives 12 ms dits");

    // swap: tip closed gives dahs; mono plug detection still uses the ring wire
    keyer_init(&k, KM_IAMBIC_A, 20); k.swap = true; log[0] = 0;
    run(&k, &t, 400, true, false, log, sizeof log);
    run(&k, &t, 300, false, false, log, sizeof log);
    printf("swap : %s\n", log);
    CHECK(strstr(log, "180+") != NULL && strstr(log, " 60+") == NULL, "swap: tip contact sends dahs");
    keyer_init(&k, KM_AUTO, 20); k.swap = true;
    for (int i = 0; i < 3100; i++) keyer_tick(&k, false, true, t++);
    CHECK(keyer_is_straight(&k), "swap: mono plug still detected on the ring");
    log[0] = 0;
    run(&k, &t, 50, true, true, log, sizeof log);
    run(&k, &t, 20, false, true, log, sizeof log);
    CHECK(strstr(log, "50+") != NULL, "swap: straight key on the tip still works");

    // PASSTHRU never keys
    keyer_init(&k, KM_PASSTHRU, 20); bool any = false;
    for (int i = 0; i < 300; i++) any |= keyer_tick(&k, true, true, t++);
    CHECK(!any, "passthrough mode does not key");

    printf(fails ? "\n%d FAILED\n" : "\nALL PASSED\n", fails);
    return fails != 0;
}
