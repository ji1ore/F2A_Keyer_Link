// proto.c - see proto.h
#include "proto.h"
#include <string.h>

void proto_rx_init(proto_rx_t *r) { r->len = 0; }

int proto_pkt_len(uint8_t b0) {
    switch (b0) {
    case PK_KEY_OFF:
    case PK_KEY_ON:   return 10;
    case PK_SYNC_RSP: return 9;
    case PK_WPM:
    case PK_SWAP:
    case PK_PTT:      return 2;
    case PK_PARAM:    return 4;
    case PK_HELLO:
    case PK_SAVE:     return 1;
    default:          return 0;
    }
}

void proto_feed(proto_rx_t *r, const uint8_t *data, int n, proto_pkt_cb cb, void *ctx) {
    for (int i = 0; i < n; i++) {
        if (r->len >= (int)sizeof r->buf) r->len = 0;   // should never happen
        r->buf[r->len++] = data[i];
        // consume as many packets as possible
        for (;;) {
            if (r->len == 0) break;
            int need = proto_pkt_len(r->buf[0]);
            if (need == 0) {                  // unknown byte: drop it (same as the apps)
                memmove(r->buf, r->buf + 1, (size_t)(r->len - 1));
                r->len--;
                continue;
            }
            if (r->len < need) break;
            cb(ctx, r->buf, need);
            memmove(r->buf, r->buf + need, (size_t)(r->len - need));
            r->len -= need;
        }
    }
}

int proto_sysex_encode(const uint8_t *pkt, int n, uint8_t *out) {
    int o = 0;
    out[o++] = 0xF0;
    out[o++] = SYSEX_ID0;
    out[o++] = SYSEX_ID1;
    out[o++] = SYSEX_ID2;
    for (int i = 0; i < n; i++) {
        out[o++] = (uint8_t)(pkt[i] >> 4);
        out[o++] = (uint8_t)(pkt[i] & 0x0F);
    }
    out[o++] = 0xF7;
    return o;
}

void sysex_rx_init(sysex_rx_t *s) { s->len = 0; s->in_sysex = false; }

int sysex_rx_byte(sysex_rx_t *s, uint8_t b, uint8_t *pkt) {
    if (b == 0xF0) { s->in_sysex = true; s->len = 0; s->raw[s->len++] = b; return 0; }
    if (!s->in_sysex) return 0;
    if (b >= 0xF8) return 0;                      // real-time bytes may appear inside SysEx
    if (b == 0xF7) {
        s->in_sysex = false;
        int L = s->len;
        if (L < 4 || s->raw[1] != SYSEX_ID0 || s->raw[2] != SYSEX_ID1 || s->raw[3] != SYSEX_ID2) return 0;
        int nib = L - 4;
        if (nib <= 0 || (nib & 1)) return 0;
        int n = nib / 2;
        for (int i = 0; i < n; i++) {
            uint8_t hi = s->raw[4 + 2 * i], lo = s->raw[5 + 2 * i];
            if (hi > 0x0F || lo > 0x0F) return 0;
            pkt[i] = (uint8_t)((hi << 4) | lo);
        }
        return n;
    }
    if (b & 0x80) { s->in_sysex = false; return 0; }   // other status byte aborts the SysEx
    if (s->len >= (int)sizeof s->raw) { s->in_sysex = false; return 0; }
    s->raw[s->len++] = b;
    return 0;
}

int midi_sysex_to_events(const uint8_t *sx, int n, uint8_t *ev) {
    int e = 0, i = 0;
    while (i < n) {
        int left = n - i;
        uint8_t *p = ev + 4 * e;
        if (left > 3) {                       // start / continue
            p[0] = 0x04; p[1] = sx[i]; p[2] = sx[i + 1]; p[3] = sx[i + 2]; i += 3;
        } else if (left == 3) {
            p[0] = 0x07; p[1] = sx[i]; p[2] = sx[i + 1]; p[3] = sx[i + 2]; i += 3;
        } else if (left == 2) {
            p[0] = 0x06; p[1] = sx[i]; p[2] = sx[i + 1]; p[3] = 0; i += 2;
        } else {
            p[0] = 0x05; p[1] = sx[i]; p[2] = 0; p[3] = 0; i += 1;
        }
        e++;
    }
    return e;
}

int midi_event_bytes(const uint8_t ev[4], uint8_t out[3]) {
    static const uint8_t cin_len[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};
    int n = cin_len[ev[0] & 0x0F];
    for (int i = 0; i < n; i++) out[i] = ev[1 + i];
    return n;
}
