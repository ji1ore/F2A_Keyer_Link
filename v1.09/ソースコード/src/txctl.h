// txctl.h - PTT sequencing: lead delay line, hang time, time-out timer (pure C)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PTT_AUTO = 0,    // PTT follows keying with lead + hang time
    PTT_MANUAL = 1,  // PTT only by the app (MIDI CC20); tone follows the key directly
    PTT_OFF = 2,     // never drive PTT (radio VOX); tone follows the key directly
} ptt_mode_t;

#define TXCTL_LINE 256   // max lead 255 ms

typedef struct {
    ptt_mode_t mode;
    uint16_t lead_ms;   // PTT -> first tone delay (0..254)
    uint16_t hang_ms;   // keep PTT after the last tone
    uint32_t tot_ms;    // continuous-PTT time-out
    // runtime
    uint8_t line[TXCTL_LINE];
    uint32_t idx;
    bool ptt;
    uint32_t last_act;
    uint32_t ptt_since;
    bool tot_lock;
} txctl_t;

void txctl_init(txctl_t *c, ptt_mode_t mode, uint16_t lead_ms, uint16_t hang_ms, uint32_t tot_ms);
void txctl_reset(txctl_t *c);
// call every 1 ms. key = keyer output OR app key, manual = app PTT request
void txctl_tick(txctl_t *c, bool key, bool manual, uint32_t now, bool *tone, bool *ptt);

#ifdef __cplusplus
}
#endif
