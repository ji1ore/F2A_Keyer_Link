// ADC 48077 Hz (速い) / 47920 Hz (遅い) を 1 ms ごとのかたまりで入れ、USB は 1 ms に 48 サンプル取り出す。
// 出力の 700 Hz トーンの周波数が 0.25 秒ごとにどれだけ揺れるか、バッファが尽きないかを調べる
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "../src/rate_adapt.h"
#define RB 8192
static int16_t rb[RB]; static unsigned wr, rd;
static int16_t pop(void *c) { (void)c; return rb[rd++ % RB]; }
static int run(double adc_hz, int verbose) {
  wr = rd = 0; ra_t r; ra_init(&r, 960);
  double adc_t = 0, ph = 0; int fails = 0; int primed = 0;
  int nout = 48000 * 20; static int16_t out[48000 * 20]; int o = 0; unsigned under = 0; unsigned minfill = 99999, maxfill = 0;
  for (int ms = 0; ms < 20000; ms++) {
    // ADC: jittery chunk timing (sometimes 2 chunks in one ms)
    adc_t += adc_hz / 1000.0;
    int jit = (rand() % 3 == 0) ? 0 : 1;
    static double pend = 0; pend += adc_hz / 1000.0;
    if (jit) { while (pend >= 1) { rb[wr++ % RB] = (int16_t)(15000 * sin(ph)); ph += 2 * M_PI * 700.0 / adc_hz; pend -= 1; } }
    unsigned fill = wr - rd;
    if (!primed) { if (fill >= 960) primed = 1; else continue; }
    if (fill < minfill && ms > 3000) minfill = fill; if (fill > maxfill && ms > 3000) maxfill = fill;
    if (ra_run(&r, fill, pop, 0, out + o, 48) < 0) { under++; continue; }
    o += 48;
  }
  // measure frequency per 0.25 s by zero crossings (after 3 s)
  double fmin = 1e9, fmax = 0;
  for (int s = 48000 * 3; s + 12000 < o; s += 12000) {
    int first = -1, last = -1, cnt = 0;
    for (int i = s; i < s + 12000; i++) if (out[i - 1] < 0 && out[i] >= 0) { double fr = i - (double)out[i] / (out[i] - out[i - 1]); if (first < 0) first = i, cnt = 0; last = i; cnt++; (void)fr; }
    double f = (cnt - 1) / ((last - first) / 48000.0);
    if (f < fmin) fmin = f; if (f > fmax) fmax = f;
  }
  printf("ADC %.0f Hz: out tone %.2f..%.2f Hz  ratio %.5f  under %u  fill %u..%u\n", adc_hz, fmin, fmax, r.ratio, under, minfill, maxfill);
  if (under > 0 || fmax - fmin > 2.0 || fabs((fmin + fmax) / 2 - 700) > 1.5) fails++;
  return fails;
}
int main(void) { int f = 0; f += run(48077, 1); f += run(47920, 1); f += run(48000, 1); f += run(48240, 1); printf(f ? "FAIL\n" : "PASS\n"); return f; }
