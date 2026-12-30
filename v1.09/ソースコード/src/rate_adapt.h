// rate_adapt.h - ADC (ATOM の時計) と USB (スマホの時計) の速さのずれを、なめらかに合わせる
//
// 以前は「バッファが溜まりすぎたら 1 パケットごとに 1 サンプル間引く」方式だったため、
// 間引いている間だけ音が 2% (48→49) 高くなり、トーンが揺らいだり音程がずれたように聞こえた。
// ここでは、バッファの量から速さの比 (ratio, 1.000 前後) をゆっくり決め、
// 直線補間で常に同じ比で読み出す。ずれ (0.1〜0.3% 程度) は一定の比で吸収されるので音程は揺れない。
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float target;      // 目標のバッファ量 (サンプル)
    float fill_avg;    // バッファ量の平均 (約 100 ms)
    float integ;       // 積分 (定常的な時計のずれ)
    float ratio;       // 入力サンプル / 出力サンプル
    float frac;        // x0〜x1 の間の位置 (0..1)
    int16_t x0, x1;
    int started;
} ra_t;

void ra_init(ra_t *r, float target);
void ra_reset(ra_t *r);
// 出力を n 個作る。pop() は入力を 1 サンプル取り出す。fill は今の入力の残り。
// 入力が足りなければ何もせず -1、そうでなければ取り出した数を返す
int ra_run(ra_t *r, uint32_t fill, int16_t (*pop)(void *), void *ctx, int16_t *out, int n);

#ifdef __cplusplus
}
#endif
