// uac_mic.h - USB Audio Class 1.0 マイク (1ch / 16bit / 48 kHz) を Arduino の TinyUSB に追加する
// リグの受信音をスマホへ送るマイクと、(設定で ON のとき) PTT ボタンの音声をリグの MIC へ出すスピーカー。
#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UAC_RATE      48000     // USB マイクとして一番一般的な 48 kHz (Android の USB 音声で確実に扱える)
#define UAC_SPF       (UAC_RATE / 1000)          // 48 samples per 1 ms frame
#define UAC_EP_SIZE   ((UAC_SPF + 1) * 2)        // 98 bytes (49 samples, +1 for rate adaptation)

// USB.begin() より前に呼ぶ (インタフェースを登録する)
void uac_mic_register(void);
// スピーカー (スマホ → ATOM の音声。PTT ボタンでの音声送信用) を付けるか。uac_mic_register() より前に呼ぶ
// (iPhone は USB に音声出力があると本体スピーカーで鳴らせなくなるので、設定で外せるようにしている)
void uac_spk_enable(bool on);
// スマホが音声を送っている (スピーカーの Alternate Setting 1) なら true
bool uac_spk_streaming(void);
uint32_t uac_spk_packets(void);
// スピーカーの音を n サンプル取り出す (1 ms ごと)。音がなければ 0 を返し、out は無音
int uac_spk_read(int16_t *out, int n);
// ADC側から 16bit サンプルを書き込む (1つのタスクからだけ呼ぶこと)
void uac_mic_push(const int16_t *s, int n);
// ホストが録音中 (Alternate Setting 1) なら true
bool uac_mic_streaming(void);
// 統計 (デバッグ用)
uint32_t uac_mic_underruns(void);
uint32_t uac_mic_overruns(void);
// 調査用: 送ったパケット数 / SET_INTERFACE を受けた回数 / ホストが指定したサンプルレート
uint32_t uac_mic_packets(void);
uint32_t uac_mic_setitf_count(void);
uint32_t uac_mic_host_rate(void);
uint8_t  uac_mic_alt(void);
// 内部用 (PC テスト用に公開): take 個 (n-1..n+1) のサンプルを n 個に詰める
void uac_pack(const int16_t *in, int take, int16_t *out, int n);

#ifdef __cplusplus
}
#endif
