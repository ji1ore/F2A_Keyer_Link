// rate_adapt.c - see rate_adapt.h
#include "rate_adapt.h"

#define RA_AVG     0.01f      // バッファ量の平均 (1 ms ごと → 約 100 ms)
#define RA_KP      0.02f      // 目標の 2 倍溜まったら +2% の方向へ (平均化しているので実際の変化はごくゆっくり)
#define RA_KI      0.000005f  // 定常のずれ (時計の差) を数秒かけて吸収
#define RA_IMAX    0.004f
#define RA_RMAX    0.006f     // 比は 1 ± 0.6% まで (音程の変化は聞こえない大きさ)

void ra_init(ra_t *r, float target) { r->target = target; ra_reset(r); r->integ = 0; }

void ra_reset(ra_t *r) {
    r->fill_avg = r->target; r->ratio = 1.0f + r->integ; r->frac = 0; r->x0 = r->x1 = 0; r->started = 0;
}

int ra_run(ra_t *r, uint32_t fill, int16_t (*pop)(void *), void *ctx, int16_t *out, int n) {
    r->fill_avg += RA_AVG * ((float)fill - r->fill_avg);
    float err = (r->fill_avg - r->target) / r->target;
    r->integ += RA_KI * err;
    if (r->integ > RA_IMAX) r->integ = RA_IMAX;
    if (r->integ < -RA_IMAX) r->integ = -RA_IMAX;
    float ratio = 1.0f + RA_KP * err + r->integ;
    if (ratio > 1.0f + RA_RMAX) ratio = 1.0f + RA_RMAX;
    if (ratio < 1.0f - RA_RMAX) ratio = 1.0f - RA_RMAX;
    r->ratio = ratio;

    int need = (int)(r->frac + n * ratio) + 1 + (r->started ? 0 : 2);
    if ((int)fill < need) return -1;
    int popped = 0;
    if (!r->started) { r->x0 = pop(ctx); r->x1 = pop(ctx); popped = 2; r->started = 1; r->frac = 0; }
    for (int i = 0; i < n; i++) {
        float y = (float)r->x0 + r->frac * (float)(r->x1 - r->x0);
        out[i] = (int16_t)(y >= 0 ? y + 0.5f : y - 0.5f);
        r->frac += ratio;
        while (r->frac >= 1.0f) { r->frac -= 1.0f; r->x0 = r->x1; r->x1 = pop(ctx); popped++; }
    }
    return popped;
}
