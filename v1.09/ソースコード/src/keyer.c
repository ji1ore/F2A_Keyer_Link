// keyer.c - iambic A/B + straight keyer with automatic straight-key detection
#include "keyer.h"

static uint32_t dit_ms(const keyer_t *k) {
    uint8_t w = k->wpm < 5 ? 5 : (k->wpm > 99 ? 99 : k->wpm);   // 5..99 WPM (Wifi_Rig_CW と同じ範囲)
    return 1200u / w;
}

void keyer_init(keyer_t *k, key_mode_t mode, uint8_t wpm) {
    k->mode = mode;
    k->wpm = wpm;
    k->swap = false;
    k->st = ST_IDLE;
    k->cur = EL_DIT;
    k->t_end = 0;
    k->dit_mem = k->dah_mem = false;
    k->dash_low_since = 0;
    k->dash_was_low = false;
    k->auto_straight = false;
}

void keyer_set_mode(keyer_t *k, key_mode_t mode) {
    k->mode = mode;
    k->st = ST_IDLE;
    k->dit_mem = k->dah_mem = false;
    k->auto_straight = false;
}

void keyer_set_wpm(keyer_t *k, uint8_t wpm) { k->wpm = wpm; }

void keyer_force_straight(keyer_t *k) {
    if (k->mode != KM_AUTO) return;
    k->auto_straight = true;
    k->dash_was_low = true;
    k->st = ST_IDLE;
    k->dit_mem = k->dah_mem = false;
}

bool keyer_is_straight(const keyer_t *k) {
    return k->mode == KM_STRAIGHT || (k->mode == KM_AUTO && k->auto_straight);
}

static void start(keyer_t *k, element_t e, uint32_t now) {
    k->st = ST_ON;
    k->cur = e;
    k->t_end = now + (e == EL_DIT ? dit_ms(k) : 3u * dit_ms(k));
    if (e == EL_DIT) k->dit_mem = false; else k->dah_mem = false;
}

bool keyer_tick(keyer_t *k, bool tip, bool ring, uint32_t now) {
    if (k->mode == KM_PASSTHRU) return false;
    bool dot = tip, dash = ring;     // wiring view (straight-key detection uses the ring)

    // --- automatic straight-key detection (mono plug shorts DASH to GND) ---
    if (k->mode == KM_AUTO) {
        if (dash) {
            if (!k->dash_was_low) { k->dash_was_low = true; k->dash_low_since = now; }
            if (!k->auto_straight && (now - k->dash_low_since) >= KEYER_AUTO_STRAIGHT_MS) {
                k->auto_straight = true;
                k->st = ST_IDLE;
                k->dit_mem = k->dah_mem = false;
            }
        } else {
            k->dash_was_low = false;
            if (k->auto_straight) {          // plug changed back to a paddle
                k->auto_straight = false;
                k->st = ST_IDLE;
            }
        }
    }

    if (keyer_is_straight(k)) return tip;

    if (k->swap) { dot = ring; dash = tip; }

    bool mode_b = (k->mode == KM_IAMBIC_B);   // AUTO は Wifi_Rig_CW DUALKEY と同じ Mode A

    switch (k->st) {
    case ST_IDLE:
        if (dot) start(k, EL_DIT, now);
        else if (dash) start(k, EL_DAH, now);
        else return false;
        return true;

    case ST_ON:
        if (k->cur == EL_DIT && dash) k->dah_mem = true;
        if (k->cur == EL_DAH && dot) k->dit_mem = true;
        if ((int32_t)(now - k->t_end) >= 0) {
            k->st = ST_GAP;
            k->t_end = now + dit_ms(k);
            return false;
        }
        return true;

    case ST_GAP:
        if (k->cur == EL_DIT && dash) k->dah_mem = true;
        if (k->cur == EL_DAH && dot) k->dit_mem = true;
        if ((int32_t)(now - k->t_end) < 0) return false;
        {
            bool want_dah = mode_b ? (k->dah_mem || dash) : dash;
            bool want_dit = mode_b ? (k->dit_mem || dot) : dot;
            if (k->cur == EL_DIT) {
                if (want_dah) start(k, EL_DAH, now);
                else if (dot) start(k, EL_DIT, now);
                else { k->st = ST_IDLE; k->dit_mem = k->dah_mem = false; return false; }
            } else {
                if (want_dit) start(k, EL_DIT, now);
                else if (dash) start(k, EL_DAH, now);
                else { k->st = ST_IDLE; k->dit_mem = k->dah_mem = false; return false; }
            }
        }
        return true;
    }
    return false;
}
