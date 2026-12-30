// proto.h - F2A Keyer Link のスマホとのパケット (Wifi_Rig_CW 互換 + 拡張)  pure C, PCでテスト可能
//
// ■ Wifi_Rig_CW と同じパケット (F2A Keyer / WifiRigCTRL の既存処理がそのまま使える)
//   Atom → スマホ
//     E0 t3 t2 t1 t0                 時刻同期要求 (t = Atom の millis 下位32bit)
//     01|00 01 o7..o0                キー ON/OFF (キーヤー処理済み)  o = 実行予定時刻(スマホ時計)
//     E2 w                           速度 WPM (5-99)
//   スマホ → Atom
//     E1 s7..s0                      時刻同期応答 (s = スマホの時刻 ms)
//     E2 w                           速度 WPM (5-99)
//     E3 0|1                         パドル左右入替
//
// ■ F2A Keyer Link の拡張 (スマホが E6 を送るまで Atom からは送らない = 旧アプリを壊さない)
//   スマホ → Atom
//     01|00 xx o7..o0                アプリのキーヤーからのキー ON/OFF (即時実行、o は無視)
//     E4 0|1                         手動PTT
//     E5 id vh vl                    設定変更 (値は16bit)
//     E6                             拡張モード開始 + 状態要求
//     E8                             設定を保存 (EEPROM)
//   Atom → スマホ
//     E4 0|1                         PTT 状態
//     E5 id vh vl                    設定値
//     E7 major minor                 ファームのバージョン
//     E9 flags                       状態 bit0=ストレートキー判定中 bit1=TOT(送信時間制限)作動中
//     EA mh ml ph pl [sh sl uh ul i a r]  受信入力の ADC 平均(約2048が正常)・振れ幅、USB マイクの毎秒パケット数・アンダーラン・
//                                    SET_INTERFACE 回数・alt・ホスト指定レート(kHz)。0.5 秒ごと
//
// ■ USB MIDI では上のパケット1つを SysEx 1つに入れる
//     F0 7D 46 4C  (各バイトを上位4bit, 下位4bit の2バイトに分けて並べる)  F7
//     7D = 非商用ID, 46 4C = 'F' 'L'
#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// packet heads
#define PK_KEY_OFF   0x00
#define PK_KEY_ON    0x01
#define PK_SYNC_REQ  0xE0
#define PK_SYNC_RSP  0xE1
#define PK_WPM       0xE2
#define PK_SWAP      0xE3
#define PK_PTT       0xE4
#define PK_PARAM     0xE5
#define PK_HELLO     0xE6
#define PK_VERSION   0xE7
#define PK_SAVE      0xE8
#define PK_STATUS    0xE9
#define PK_RXLEVEL   0xEA   // Atom→スマホ: EA mean_hi mean_lo p2p_hi p2p_lo (受信入力 ADC 0..4095 の平均と振れ幅、0.5 秒ごと)

// parameter ids for PK_PARAM
#define PID_WPM       1   // 5..99
#define PID_TONE_HZ   2   // 300..1500
#define PID_TX_LEVEL  3   // 0..127
#define PID_RX_GAIN   4   // 0..127 (32 = x1)
#define PID_KEY_MODE  5   // 0 AUTO, 1 STRAIGHT, 2 IAMBIC A, 3 IAMBIC B, 4 PASSTHRU
#define PID_PTT_MODE  6   // 0 AUTO, 1 MANUAL, 2 OFF(VOX)
#define PID_PTT_LEAD  7   // ms 0..250
#define PID_PTT_HANG  8   // ms 0..5000
#define PID_SWAP      9   // 0/1
#define PID_SPK_OUT   10   // USB スピーカー (PTT ボタンの音声送信) 0/1。次に USB をつなぎ直したときから有効
#define PID_COUNT     10

#define SYSEX_ID0 0x7D
#define SYSEX_ID1 0x46
#define SYSEX_ID2 0x4C
#define PROTO_MAX_PKT 16   // (EA は 12 バイト)

// ---- byte stream (USB CDC) -> packets ------------------------------------------
typedef struct {
    uint8_t buf[32];
    int len;
} proto_rx_t;

typedef void (*proto_pkt_cb)(void *ctx, const uint8_t *pkt, int len);

void proto_rx_init(proto_rx_t *r);
// Length of a phone->Atom packet whose first byte is b0 (0 = unknown byte, skip it)
int proto_pkt_len(uint8_t b0);
// feed bytes, cb is called for every complete packet
void proto_feed(proto_rx_t *r, const uint8_t *data, int n, proto_pkt_cb cb, void *ctx);

// ---- packet <-> SysEx --------------------------------------------------------------
// returns SysEx length written to out (out needs 6 + 2*n bytes)
int proto_sysex_encode(const uint8_t *pkt, int n, uint8_t *out);

typedef struct {
    uint8_t raw[6 + 2 * PROTO_MAX_PKT];
    int len;
    bool in_sysex;
} sysex_rx_t;

void sysex_rx_init(sysex_rx_t *s);
// feed one MIDI byte. When a complete F2A Link SysEx arrived, writes the packet to pkt
// and returns its length, otherwise returns 0.
int sysex_rx_byte(sysex_rx_t *s, uint8_t b, uint8_t *pkt);

// ---- SysEx bytes <-> USB-MIDI event packets (4 bytes each, cable 0) ---------------
// returns the number of 4-byte event packets written to ev (needs (n+2)/3 * 4 bytes)
int midi_sysex_to_events(const uint8_t *sx, int n, uint8_t *ev);
// extract the MIDI data bytes of one USB-MIDI event packet; returns count (0..3)
int midi_event_bytes(const uint8_t ev[4], uint8_t out[3]);

#ifdef __cplusplus
}
#endif
