// txctl.c
#include "txctl.h"
#include <string.h>

void txctl_reset(txctl_t *c) {
    memset(c->line, 0, sizeof c->line);
    c->idx = 0;
    c->ptt = false;
    c->last_act = 0;
    c->ptt_since = 0;
    c->tot_lock = false;
}

void txctl_init(txctl_t *c, ptt_mode_t mode, uint16_t lead_ms, uint16_t hang_ms, uint32_t tot_ms) {
    c->mode = mode;
    c->lead_ms = lead_ms > TXCTL_LINE - 2 ? TXCTL_LINE - 2 : lead_ms;
    c->hang_ms = hang_ms;
    c->tot_ms = tot_ms;
    txctl_reset(c);
}

void txctl_tick(txctl_t *c, bool key, bool manual, uint32_t now, bool *tone, bool *ptt) {
    // delay line for the tone (lets PTT settle before the first element)
    c->line[c->idx % TXCTL_LINE] = key;
    uint16_t lead = (c->mode == PTT_AUTO) ? c->lead_ms : 0;
    bool delayed = c->line[(c->idx + TXCTL_LINE - lead) % TXCTL_LINE];
    c->idx++;

    bool want_ptt;
    bool t;
    switch (c->mode) {
    case PTT_AUTO: {
        bool act = key || delayed || manual;
        if (act) { c->last_act = now; want_ptt = true; }
        else want_ptt = c->ptt && (now - c->last_act) < c->hang_ms;
        t = delayed;
        break;
    }
    case PTT_MANUAL:
        want_ptt = manual;
        t = key;
        break;
    default: /* PTT_OFF */
        want_ptt = false;
        t = key;
        break;
    }

    // time-out timer: after tot_ms of continuous PTT drop everything until idle
    if (want_ptt && !c->ptt) c->ptt_since = now;
    if (want_ptt && c->tot_ms && (now - c->ptt_since) >= c->tot_ms) c->tot_lock = true;
    if (c->tot_lock) {
        if (!key && !manual && !delayed) c->tot_lock = false;
        want_ptt = false;
        t = false;
    }

    c->ptt = want_ptt;
    *ptt = want_ptt;
    *tone = t;
}
