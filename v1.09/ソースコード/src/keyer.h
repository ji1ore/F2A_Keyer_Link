// keyer.h - pure-C CW keyer logic (no ESP-IDF dependency, unit-testable on a PC)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KM_AUTO = 0,      // iambic A (Wifi_Rig_CW DUALKEY と同じ), mono plug (DASH held low) -> straight
    KM_STRAIGHT = 1,  // DOT contact = straight key / external keyer output
    KM_IAMBIC_A = 2,
    KM_IAMBIC_B = 3,
    KM_PASSTHRU = 4,  // paddles disabled: only the phone app keys (パドル無効)
} key_mode_t;

typedef enum { ST_IDLE, ST_ON, ST_GAP } keyer_state_t;
typedef enum { EL_DIT, EL_DAH } element_t;

typedef struct {
    key_mode_t mode;
    uint8_t wpm;
    bool swap;                 // paddle left/right swap (does not affect straight-key wiring)
    // runtime
    keyer_state_t st;
    element_t cur;
    uint32_t t_end;
    bool dit_mem, dah_mem;
    uint32_t dash_low_since;   // for auto straight detection
    bool dash_was_low;
    bool auto_straight;
} keyer_t;

#define KEYER_AUTO_STRAIGHT_MS 3000u

void keyer_init(keyer_t *k, key_mode_t mode, uint8_t wpm);
void keyer_set_mode(keyer_t *k, key_mode_t mode);
void keyer_set_wpm(keyer_t *k, uint8_t wpm);
// tip/ring = debounced contact state of the jack as wired (true = closed).
// tip = dot / straight key, ring = dash. Swap is applied inside for paddles only.
// Returns the key output.
bool keyer_tick(keyer_t *k, bool tip, bool ring, uint32_t now_ms);
// true when the keyer currently treats the jack as a straight key
bool keyer_is_straight(const keyer_t *k);
// AUTO mode: treat the jack as a straight key now (used when DASH is low at power-on)
void keyer_force_straight(keyer_t *k);

#ifdef __cplusplus
}
#endif
