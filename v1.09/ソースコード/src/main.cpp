/*=============================================================================*
 * F2A Keyer Link  Ver1.05   (M5Stack AtomS3 / AtomS3 Lite / AtomS3R / Atom VoiceS3R
 *                            + ATOM RIG IF v0.5)
 *
 * Wifi_Rig_CW (Remotekeyer_M5StackS3_Client / DUALKEY_Android) をベースに、
 * クライアント(パドル入力)とサーバー(リグのキーイング)を1台にまとめたもの。
 *
 *   - パドル / 縦振り電鍵 → 内蔵キーヤー → F2A トーン(PDM, G6) をリグのMIC端子へ + PTT(G38)
 *   - キーの ON/OFF を Wifi_Rig_CW と同じパケットでスマホへ送る → スマホがサイドトーンを鳴らす
 *   - スマホ(F2A Keyer)のキーヤーからのキーを受けて同じように送信する
 *   - リグの受信音(G5, ADC) を USB マイク(UAC1 48kHz)としてスマホへ送る
 *
 * USB は1本で複合デバイス:
 *   USB MIDI      : iOS / Android 用。Wifi_Rig_CW と同じパケットを SysEx に入れて送受信
 *   (CDC シリアルは F2A_USE_CDC=1 でビルドしたときだけ。既定では使わない: 下の説明参照)
 *   USB オーディオ: 受信音 (入力専用。スマホの音はスマホのスピーカーから鳴る)
 *
 * パケット仕様は proto.h と README_ja.md を参照。
 *
 * Copyright (C) 2025- JI1ORE
 *=============================================================================*/
#include <Arduino.h>
#include <EEPROM.h>
#include "M5Unified.h"
#include "USB.h"
// CDC (シリアル) は既定で使わない。
// arduino-esp32 3.x の ESP32-S3 用 USB ドライバは IN 端点の送信 FIFO 番号を有効化した順に払い出すため、
// CDC (端点 4/5 固定) と MIDI・USB マイクを同時に使うと FIFO の割り当てが重なり、MIDI の通信で受信音が壊れた。
// MIDI と USB マイクだけなら端点番号と FIFO 番号が一致する (MIDI=1, マイク=2)。
#ifndef F2A_USE_CDC
#define F2A_USE_CDC 0
#endif
#if F2A_USE_CDC
#include "USBCDC.h"
#endif
#include "USBMIDI.h"
#include <Adafruit_NeoPixel.h>
#include "driver/i2s_pdm.h"
#include "esp_adc/adc_continuous.h"
#include "tusb.h"

#include "keyer.h"
#include "txctl.h"
#include "proto.h"
#include "uac_mic.h"

// ---- バージョン ----------------------------------------------------------------
#define FW_NAME       "F2A Keyer Link"
#define FW_VER_MAJOR  1
#define FW_VER_MINOR  9

// ---- ピン定義 (ATOM RIG IF v0.5 / AtomS3 系の底面ヘッダ) ------------------------
const int RX_ADC_PIN  = 5;    // ADC1_CH4 : リグのSP(受信音) 1.65V バイアス
const int TONE_PIN    = 6;    // I2S0 PDM : F2A トーン → RC 2段 → 分圧 → MIC/PTT
const int DIT_PIN     = 7;    // KEY ジャック Tip  : 短点 / 縦振り (LOW=押下)
const int DAH_PIN     = 8;    // KEY ジャック Ring : 長点 (モノラルプラグで常時LOW)
const int PTT_PIN     = 38;   // PC817 : HIGH=送信
const int LED_PIN     = 35;   // AtomS3 Lite の WS2812 (他の機種では使わない)
#define RX_ADC_CHANNEL ADC_CHANNEL_4

// ---- 動作パラメータ (Wifi_Rig_CW と同じ値のものはそのまま) -----------------------
static const unsigned long MAX_ON_DURATION = 3000;   // キー押しっぱなし安全タイマー
static const unsigned long SYNC_INTERVAL   = 1500;   // 時刻同期要求の間隔
static const int           SYNC_SAMPLE_COUNT = 10;
static const int           FIXED_DELAY_MS  = 100;    // USB 時の fixedDelayMs (Wifi_Rig_CW と同じ)
static const unsigned long LINK_TIMEOUT    = 6000;   // 同期応答が途絶えたらアプリ終了とみなす
static const uint32_t      TOT_MS          = 180000; // 送信時間制限 3分
static const int           DEBOUNCE_MS     = 3;
static const int           AUDIO_RATE      = 48000;  // トーン生成 (PDM) のサンプルレート
static const int           TONE_BLOCK      = 48;     // 1 ms

// ---- EEPROM -------------------------------------------------------------------
#define EEPROM_SIZE   64
#define SETTINGS_MAGIC 0xA6
struct __attribute__((packed)) SettingsEEPROM {
  uint8_t  magic;
  uint8_t  wpm;        // 5..99
  uint16_t toneHz;     // 300..1500
  uint8_t  txLevel;    // 0..127
  uint8_t  rxGain;     // 0..127 (32 = x1)
  uint8_t  keyMode;    // key_mode_t
  uint8_t  pttMode;    // ptt_mode_t
  uint16_t pttLead;    // ms
  uint16_t pttHang;    // ms
  uint8_t  swap;       // 0/1
  uint8_t  spkOut;     // USB スピーカー (PTT ボタンの音声送信)。0x80 | 0/1。1.08 から初期値 OFF (0x80 の印がない古い値は OFF にする)
};
static const SettingsEEPROM DEFAULT_SETTINGS = {
  SETTINGS_MAGIC, 20, 700,
  25,          // R5=10k の手組み基板向け。R5=47k (設計値) なら 110 前後
  32,          // 受信ゲイン (32 = 等倍)。127 (約4倍) だと受信音が振り切れて歪んだ
  KM_AUTO, PTT_AUTO, 40, 600, 0,
  0x80         // USB スピーカーなし (iPhone で「ヘッドフォン」扱いにならず、MIDI + 受信音マイクだけの機器にする)
};
static SettingsEEPROM cfg = DEFAULT_SETTINGS;
static volatile uint32_t cfgVersion = 1;         // 変更のたびに +1 (キーヤータスクが拾う)
static unsigned long saveDueMs = 0;              // 0 = 保存予定なし

// ---- USB ----------------------------------------------------------------------
#if F2A_USE_CDC
USBCDC  USBSerial(0);
#endif
USBMIDI MIDI;

// ---- LED / 表示 ----------------------------------------------------------------
static Adafruit_NeoPixel pixels(1, LED_PIN, NEO_GRB + NEO_KHZ800);
static bool hasLed = false;
static bool hasDisplay = false;

// ---- キーヤータスクとの共有 -----------------------------------------------------
static volatile bool appKey      = false;   // アプリのキーヤーからのキー
static volatile bool manualPtt   = false;   // アプリの手動PTT
static volatile bool toneOn      = false;   // トーンタスクへの指示
static volatile bool pttOn       = false;
static volatile bool straightNow = false;
static volatile bool totLock     = false;
static volatile bool maxOnLock   = false;
static volatile bool forceStraightAtBoot = false;
static volatile bool sideKey     = false;   // スマホへ送っているキー状態 (LED 表示用)
// 受信音の入力状態 (ADC の生の値 0..4095、50 ms ごとに更新)。LED 表示と確認用パケット(EA)に使う
static volatile uint16_t rxMean = 0;      // 平均 = バイアス電圧 (約 2048 = 1.65 V が正常)
static volatile uint16_t rxP2P  = 0;      // 最大 - 最小 = 音の大きさ

enum EvType : uint8_t { EV_KEY, EV_PTT, EV_STATUS };
struct KeyEv { EvType type; bool on; uint32_t ms; };
static QueueHandle_t evQueue;

// ---- スマホとのリンク (CDC と MIDI でそれぞれ持つ) --------------------------------
struct Link {
  const char   *name;
  bool          isMidi;
  proto_rx_t    rx;
  sysex_rx_t    sx;
  bool          timeSynced;
  bool          syncCollecting;
  int           syncSampleIndex;
  int64_t       syncOffsets[SYNC_SAMPLE_COUNT];
  int64_t       delayOffsetMs;
  unsigned long lastSyncTxMs;
  unsigned long lastRxMs;
  bool          ext;          // E6 を受けた = F2A Keyer Link 対応アプリ
};
static Link linkCdc  = {"CDC",  false};
static Link linkMidi = {"MIDI", true};
static Link *links[2] = {&linkCdc, &linkMidi};

// ---- プロトタイプ --------------------------------------------------------------
static void keyerTask(void *);
static void toneTask(void *);
static void adcTask(void *);
static void displayTask(void *);
static void loadSettings();
static void saveSettings();
static void markSettingsChanged(bool save);
static void resetLink(Link &l);
static void sendPacket(Link &l, const uint8_t *p, int n);
static void sendSyncRequest(Link &l);
static void sendKeyPacket(Link &l, bool on, uint32_t ms);
static void sendParam(Link &l, uint8_t id);
static void sendAllState(Link &l);
static void onPacket(void *ctx, const uint8_t *p, int n);
static bool setParam(uint8_t id, int v);
static int  getParam(uint8_t id);
static void handleButton();
static void updateIndicators();
static void setLed(uint8_t r, uint8_t g, uint8_t b);

// =============================================================================
// setup
// =============================================================================
void setup() {
  // PTT は最初に必ず OFF
  pinMode(PTT_PIN, OUTPUT);
  digitalWrite(PTT_PIN, LOW);

  auto mcfg = M5.config();
  mcfg.external_spk = false;
  mcfg.internal_spk = false;
  mcfg.internal_mic = false;
  mcfg.internal_imu = false;     // AtomS3 の IMU は G38/G39 (=PTT/予備) と同じ I2C
  mcfg.output_power = false;
  mcfg.clear_display = true;
  M5.begin(mcfg);
  // AtomS3 では M5Unified が G38/G39 を内部 I2C にしているので解放して PTT に戻す
  M5.In_I2C.release();
  pinMode(PTT_PIN, OUTPUT);
  digitalWrite(PTT_PIN, LOW);

  auto board = M5.getBoard();
  hasLed = (board == m5::board_t::board_M5AtomS3Lite);   // G35 は AtomS3R では PSRAM なので触らない
  hasDisplay = (M5.Display.width() > 0);
  if (hasLed) { pixels.begin(); pixels.setBrightness(40); setLed(255, 120, 0); }
  M5.BtnA.setHoldThresh(1000);
  if (hasDisplay) {
    M5.Display.setRotation(0);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
  }

  EEPROM.begin(EEPROM_SIZE);
  loadSettings();

  pinMode(DIT_PIN, INPUT_PULLUP);
  pinMode(DAH_PIN, INPUT_PULLUP);
  delay(30);
  // 起動時に長点側が LOW = モノラルプラグ(縦振り電鍵 / 外部キーヤー) → すぐにストレート扱い
  // (Wifi_Rig_CW と同じく起動時のパドル状態で動作を決める)
  forceStraightAtBoot = (digitalRead(DAH_PIN) == LOW);

  // ---- USB 複合デバイス -----------------------------------------------------
#ifndef F2A_NO_UAC
  uac_spk_enable((cfg.spkOut & 1) != 0);    // PTT ボタンの音声送信用スピーカー (設定で外せる)
  uac_mic_register();                 // USB.begin() より前 (-DF2A_NO_UAC で USB マイクなしの切り分け用ビルド)
#endif
  USB.VID(0x303A);                    // Espressif VID (PID は配布前に正式に取得すること)
  USB.PID(0x4018);
  USB.productName(FW_NAME);
  USB.manufacturerName("JI1ORE");
  USB.firmwareVersion((FW_VER_MAJOR << 8) | FW_VER_MINOR);
  USB.usbPower(100);
#if F2A_USE_CDC
  USBSerial.setTxTimeoutMs(0);        // アプリが読んでいなくても止まらない
  USBSerial.begin();
#endif
  MIDI.begin();
  USB.begin();

  for (Link *l : links) { proto_rx_init(&l->rx); sysex_rx_init(&l->sx); resetLink(*l); }

  evQueue = xQueueCreate(64, sizeof(KeyEv));
  xTaskCreatePinnedToCore(keyerTask, "keyer", 4096, NULL, configMAX_PRIORITIES - 2, NULL, 1);
  xTaskCreatePinnedToCore(toneTask,  "tone",  4096, NULL, configMAX_PRIORITIES - 3, NULL, 0);
  xTaskCreatePinnedToCore(adcTask,   "rxadc", 4096, NULL, configMAX_PRIORITIES - 4, NULL, 0);
  // 画面の描画は時間がかかるので loop とは別の低優先度タスクで (スマホへのキー送信を遅らせない)
  if (hasDisplay) xTaskCreatePinnedToCore(displayTask, "disp", 6144, NULL, 1, NULL, 0);
}

// =============================================================================
// loop : スマホとの通信・表示・ボタン
// =============================================================================
void loop() {
  unsigned long now = millis();
  M5.update();

  // ---- USB 抜けたら安全側へ ---------------------------------------------------
  static bool wasMounted = false;
  bool mounted = tud_mounted();
  if (!mounted && wasMounted) {
    appKey = false; manualPtt = false;
    for (Link *l : links) resetLink(*l);
  }
  wasMounted = mounted;

#if F2A_USE_CDC
  // ---- 受信: CDC (Android) --------------------------------------------------
  {
    uint8_t buf[64];
    int avail;
    while ((avail = USBSerial.available()) > 0) {
      int n = USBSerial.read(buf, min(avail, (int)sizeof buf));
      if (n <= 0) break;
      proto_feed(&linkCdc.rx, buf, n, onPacket, &linkCdc);
    }
  }
#endif
  // ---- 受信: MIDI SysEx (iOS / Android) -------------------------------------
  {
    midiEventPacket_t ev;
    while (MIDI.readPacket(&ev)) {
      uint8_t raw[4] = {ev.header, ev.byte1, ev.byte2, ev.byte3};
      uint8_t mb[3];
      int k = midi_event_bytes(raw, mb);
      for (int i = 0; i < k; i++) {
        uint8_t pkt[PROTO_MAX_PKT];
        int n = sysex_rx_byte(&linkMidi.sx, mb[i], pkt);
        if (n > 0) onPacket(&linkMidi, pkt, n);
      }
    }
  }

  // ---- 時刻同期要求 (Wifi_Rig_CW と同じく定期送信) / アプリ終了の検出 ---------
  for (Link *l : links) {
    if (!mounted) break;
#if !F2A_USE_CDC
    if (!l->isMidi) continue;
#endif
    // 受信処理の中で millis() が進むことがあるので、差は符号付きで比べる
    if ((long)(now - l->lastSyncTxMs) >= (long)SYNC_INTERVAL) sendSyncRequest(*l);
    if (l->timeSynced && (long)(now - l->lastRxMs) > (long)LINK_TIMEOUT) {
      resetLink(*l);
      if (!linkCdc.timeSynced && !linkMidi.timeSynced) { appKey = false; manualPtt = false; }
    }
  }

  // ---- キーヤーからのイベントをスマホへ -------------------------------------
  KeyEv e;
  while (xQueueReceive(evQueue, &e, 0) == pdTRUE) {
    for (Link *l : links) {
      if (!l->timeSynced) continue;
      if (e.type == EV_KEY) sendKeyPacket(*l, e.on, e.ms);
      else if (l->ext && e.type == EV_PTT) { uint8_t p[2] = {PK_PTT, (uint8_t)(e.on ? 1 : 0)}; sendPacket(*l, p, 2); }
      else if (l->ext && e.type == EV_STATUS) {
        uint8_t p[2] = {PK_STATUS, (uint8_t)((straightNow ? 1 : 0) | (totLock ? 2 : 0))}; sendPacket(*l, p, 2);
      }
    }
  }

  // ---- 受信音の入力状態をスマホへ (拡張対応アプリのみ、0.5 秒ごと) --------------
  {
    static unsigned long lastRxLvMs = 0;
    if (now - lastRxLvMs >= 500) {
      lastRxLvMs = now;
      uint16_t m = rxMean, pp = rxP2P;
      // 調査用: USB マイクの送信パケット数(毎秒)・アンダーラン数・SET_INTERFACE 回数・alt・ホスト指定レート(kHz)
      static uint32_t lastPk = 0;
      uint32_t pk = uac_mic_packets();
      uint16_t pps = (uint16_t)((pk - lastPk) * 2); lastPk = pk;
      uint16_t und = (uint16_t)uac_mic_underruns();
      uint8_t p[12] = {PK_RXLEVEL, (uint8_t)(m >> 8), (uint8_t)m, (uint8_t)(pp >> 8), (uint8_t)pp,
                       (uint8_t)(pps >> 8), (uint8_t)pps, (uint8_t)(und >> 8), (uint8_t)und,
                       (uint8_t)uac_mic_setitf_count(), uac_mic_alt(), (uint8_t)(uac_mic_host_rate() / 1000)};
      for (Link *l : links) if (l->ext && l->timeSynced) sendPacket(*l, p, 12);
    }
  }

  // ---- 設定の遅延保存 (EEPROM の書き込み回数を減らす) -------------------------
  if (saveDueMs && (long)(now - saveDueMs) >= 0) { saveSettings(); saveDueMs = 0; }

  handleButton();
  updateIndicators();
  delay(1);
}

// =============================================================================
// キーヤータスク (1 ms 周期) : パドル → キーヤー → 安全タイマー → PTT 制御
// =============================================================================
static void keyerTask(void *) {
  keyer_t k;
  txctl_t tc;
  keyer_init(&k, (key_mode_t)cfg.keyMode, cfg.wpm);
  if (forceStraightAtBoot) keyer_force_straight(&k);
  txctl_init(&tc, (ptt_mode_t)cfg.pttMode, cfg.pttLead, cfg.pttHang, TOT_MS);
  uint32_t seenVersion = cfgVersion;
  uint8_t lastMode = cfg.keyMode, lastPttMode = cfg.pttMode;
  uint16_t lastLead = cfg.pttLead;

  bool ditDeb = false, dahDeb = false;
  uint8_t ditCnt = 0, dahCnt = 0;
  bool lastReport = false, lastPtt = false, lastStraight = false, lastTot = false;
  bool keyWas = false;
  uint32_t keyOnSince = 0;

  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, 1);
    uint32_t now = millis();

    // 設定変更の反映
    if (seenVersion != cfgVersion) {
      seenVersion = cfgVersion;
      if (cfg.keyMode != lastMode) { keyer_set_mode(&k, (key_mode_t)cfg.keyMode); lastMode = cfg.keyMode; }
      keyer_set_wpm(&k, cfg.wpm);
      if (cfg.pttMode != lastPttMode || cfg.pttLead != lastLead) {
        txctl_init(&tc, (ptt_mode_t)cfg.pttMode, cfg.pttLead, cfg.pttHang, TOT_MS);
        lastPttMode = cfg.pttMode; lastLead = cfg.pttLead;
      }
      tc.hang_ms = cfg.pttHang;
    }

    // パドル読み取り + チャタリング除去 (3 ms 同じ値が続いたら確定)
    bool rawDit = (gpio_get_level((gpio_num_t)DIT_PIN) == 0);
    bool rawDah = (gpio_get_level((gpio_num_t)DAH_PIN) == 0);
    if (rawDit != ditDeb) { if (++ditCnt >= DEBOUNCE_MS) { ditDeb = rawDit; ditCnt = 0; } } else ditCnt = 0;
    if (rawDah != dahDeb) { if (++dahCnt >= DEBOUNCE_MS) { dahDeb = rawDah; dahCnt = 0; } } else dahCnt = 0;
    // 配線どおりの値を渡す (パドル入替はキーヤー内部で。モノラルプラグ判定は常に Ring 側)
    k.swap = (cfg.swap != 0);
    bool kout = keyer_tick(&k, ditDeb, dahDeb, now);

    // 送信キー = パドル(キーヤー出力) OR アプリのキー
    bool key = kout || appKey;

    // 押しっぱなし安全タイマー (Wifi_Rig_CW の MAX_ON_DURATION と同じ 3 秒)
    if (key && !keyWas) keyOnSince = now;
    keyWas = key;
    if (key && (now - keyOnSince) > MAX_ON_DURATION) maxOnLock = true;
    if (!key) maxOnLock = false;
    if (maxOnLock) key = false;

    bool tone, ptt;
    txctl_tick(&tc, key, manualPtt, now, &tone, &ptt);
    toneOn = tone;
    if (ptt != pttOn) { pttOn = ptt; gpio_set_level((gpio_num_t)PTT_PIN, ptt ? 1 : 0); }
    straightNow = keyer_is_straight(&k);
    totLock = tc.tot_lock;

    // スマホへのイベント (サイドトーン用は「パドルのキーヤー出力」。アプリ自身のキーは返さない)
    bool report = kout && !maxOnLock;
    sideKey = report;
    KeyEv ev;
    if (report != lastReport) { lastReport = report; ev = {EV_KEY, report, now}; xQueueSend(evQueue, &ev, 0); }
    if (ptt != lastPtt)       { lastPtt = ptt;       ev = {EV_PTT, ptt, now};    xQueueSend(evQueue, &ev, 0); }
    if (straightNow != lastStraight || totLock != lastTot) {
      lastStraight = straightNow; lastTot = totLock;
      ev = {EV_STATUS, false, now}; xQueueSend(evQueue, &ev, 0);
    }
  }
}

// =============================================================================
// トーンタスク : I2S0 PDM で F2A トーン (正弦波、5 ms の立ち上がり/立ち下がり)
// =============================================================================
static void toneTask(void *) {
  i2s_chan_handle_t tx;
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  cc.dma_desc_num = 4;
  cc.dma_frame_num = TONE_BLOCK;
  cc.auto_clear = true;
  ESP_ERROR_CHECK(i2s_new_channel(&cc, &tx, NULL));
  i2s_pdm_tx_config_t pc = {
    .clk_cfg  = I2S_PDM_TX_CLK_DEFAULT_CONFIG(AUDIO_RATE),
    .slot_cfg = I2S_PDM_TX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
    .gpio_cfg = {
      .clk = I2S_GPIO_UNUSED,          // PDM のクロックは外に出さない
      .dout = (gpio_num_t)TONE_PIN,
      .invert_flags = { .clk_inv = false },
    },
  };
  ESP_ERROR_CHECK(i2s_channel_init_pdm_tx_mode(tx, &pc));
  ESP_ERROR_CHECK(i2s_channel_enable(tx));

  static float sine[256];
  for (int i = 0; i < 256; i++) sine[i] = sinf(2.0f * (float)M_PI * i / 256.0f);
  const int RAMP = AUDIO_RATE * 5 / 1000;     // 240 samples = 5 ms
  static float shape[RAMP + 1];
  for (int i = 0; i <= RAMP; i++) shape[i] = 0.5f - 0.5f * cosf((float)M_PI * i / RAMP);

  int16_t buf[TONE_BLOCK];
  uint32_t phase = 0;
  int env = 0;                                 // 0..RAMP
  for (;;) {
    uint32_t step = (uint32_t)((double)cfg.toneHz * 4294967296.0 / AUDIO_RATE);
    float amp = 32000.0f * (float)cfg.txLevel / 127.0f;
    bool on = toneOn;
    for (int i = 0; i < TONE_BLOCK; i++) {
      if (on) { if (env < RAMP) env++; } else { if (env > 0) env--; }
      if (env == 0) { buf[i] = 0; phase = 0; continue; }   // 次の符号は位相0から
      buf[i] = (int16_t)(sine[phase >> 24] * amp * shape[env]);
      phase += step;
    }
    // PTT ボタンの音声 (スマホ → USB スピーカー)。手動 PTT 中だけ MIC 端子へ出す。大きさはトーンと同じ「送信レベル」
    static int16_t vbuf[TONE_BLOCK];
    int got = uac_spk_read(vbuf, TONE_BLOCK);        // 送っていない間も読み続けて、たまらないようにする
    if (got > 0 && manualPtt) {
      float vg = (float)cfg.txLevel / 127.0f;
      for (int i = 0; i < TONE_BLOCK; i++) {
        int32_t v = (int32_t)buf[i] + (int32_t)(vbuf[i] * vg);
        buf[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
      }
    }
    size_t w;
    i2s_channel_write(tx, buf, sizeof buf, &w, portMAX_DELAY);   // DMA が実時間で消費 → 1 ms 周期
  }
}

// =============================================================================
// 受信音タスク : ADC 連続変換 48 kHz → DC 除去 → ゲイン → USB マイク (1 ms ごと)
// =============================================================================
static void adcTask(void *) {
  adc_continuous_handle_t h;
  adc_continuous_handle_cfg_t hc = {};
  hc.max_store_buf_size = 4096;
  hc.conv_frame_size = UAC_SPF * SOC_ADC_DIGI_RESULT_BYTES; // 1 ms
  ESP_ERROR_CHECK(adc_continuous_new_handle(&hc, &h));

  adc_digi_pattern_config_t pat = {};
  pat.atten = ADC_ATTEN_DB_12;
  pat.channel = RX_ADC_CHANNEL;
  pat.unit = ADC_UNIT_1;
  pat.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;
  adc_continuous_config_t ac = {};
  ac.pattern_num = 1;
  ac.adc_pattern = &pat;
  ac.sample_freq_hz = UAC_RATE;
  ac.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  ac.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  ESP_ERROR_CHECK(adc_continuous_config(h, &ac));
  ESP_ERROR_CHECK(adc_continuous_start(h));

  static uint8_t raw[4 * UAC_SPF * SOC_ADC_DIGI_RESULT_BYTES];
  static int16_t pcm[4 * UAC_SPF];
  int32_t dcAcc = 2048 << 12;                  // 12bit値 << 4 << 8
  uint32_t wSum = 0, wCnt = 0;
  uint16_t wMin = 0xFFFF, wMax = 0;
  for (;;) {
    uint32_t got = 0;
    if (adc_continuous_read(h, raw, sizeof raw, &got, 100) != ESP_OK) continue;
    int n = 0;
    int gain = cfg.rxGain;
    for (uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= got; i += SOC_ADC_DIGI_RESULT_BYTES) {
      adc_digi_output_data_t *d = (adc_digi_output_data_t *)&raw[i];
      if (d->type2.channel != RX_ADC_CHANNEL) continue;
      uint16_t r12 = d->type2.data;
      if (r12 < wMin) wMin = r12;
      if (r12 > wMax) wMax = r12;
      wSum += r12; wCnt++;
      if (wCnt >= UAC_RATE / 20) {                       // 50 ms ごとに更新
        rxMean = (uint16_t)(wSum / wCnt);
        rxP2P  = wMax - wMin;
        wSum = 0; wCnt = 0; wMin = 0xFFFF; wMax = 0;
      }
      int32_t x = (int32_t)r12 << 4;                     // 0..65520
      dcAcc += ((x << 8) - dcAcc) >> 10;                 // DC (バイアス) を追従
      int32_t y = ((x - (dcAcc >> 8)) * gain) >> 5;      // 32 = x1
      if (y > 32767) y = 32767; else if (y < -32768) y = -32768;
      pcm[n++] = (int16_t)y;
    }
    if (n) uac_mic_push(pcm, n);
  }
}

// =============================================================================
// スマホとのパケット
// =============================================================================
static void resetLink(Link &l) {
  l.timeSynced = false;
  l.syncCollecting = true;
  l.syncSampleIndex = 0;
  l.delayOffsetMs = 0;
  l.lastSyncTxMs = 0;
  l.lastRxMs = millis();
  l.ext = false;
}

static void sendPacket(Link &l, const uint8_t *p, int n) {
  if (!tud_mounted()) return;
  if (!l.isMidi) {
#if F2A_USE_CDC
    if (USBSerial.availableForWrite() >= n) USBSerial.write(p, n);
#endif
    return;
  }
  uint8_t sx[6 + 2 * PROTO_MAX_PKT];
  int sl = proto_sysex_encode(p, n, sx);
  uint8_t ev[4 * 12];
  int ne = midi_sysex_to_events(sx, sl, ev);
  for (int i = 0; i < ne; i++) {
    midiEventPacket_t m = {ev[4 * i], ev[4 * i + 1], ev[4 * i + 2], ev[4 * i + 3]};
    MIDI.writePacket(&m);
  }
}

static void sendSyncRequest(Link &l) {
  unsigned long t = millis();
  uint8_t pkt[5] = {PK_SYNC_REQ, (uint8_t)(t >> 24), (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t};
  sendPacket(l, pkt, 5);
  l.lastSyncTxMs = t;
}

// Wifi_Rig_CW と同じ 10 バイトのキーパケット (実行予定時刻はスマホ時計 + fixedDelay)
static void sendKeyPacket(Link &l, bool on, uint32_t ms) {
  uint64_t opTimeMs = (uint64_t)((int64_t)ms + l.delayOffsetMs + FIXED_DELAY_MS);
  uint8_t pkt[10];
  pkt[0] = on ? PK_KEY_ON : PK_KEY_OFF;
  pkt[1] = 0x01;
  for (int i = 0; i < 8; i++) pkt[2 + i] = (opTimeMs >> (56 - i * 8)) & 0xFF;
  sendPacket(l, pkt, 10);
}

static void sendParam(Link &l, uint8_t id) {
  int v = getParam(id);
  uint8_t p[4] = {PK_PARAM, id, (uint8_t)(v >> 8), (uint8_t)v};
  sendPacket(l, p, 4);
}

static void sendAllState(Link &l) {
  uint8_t ver[3] = {PK_VERSION, FW_VER_MAJOR, FW_VER_MINOR};
  sendPacket(l, ver, 3);
  for (uint8_t id = 1; id <= PID_COUNT; id++) sendParam(l, id);
  uint8_t ptt[2] = {PK_PTT, (uint8_t)(pttOn ? 1 : 0)};
  sendPacket(l, ptt, 2);
  uint8_t st[2] = {PK_STATUS, (uint8_t)((straightNow ? 1 : 0) | (totLock ? 2 : 0))};
  sendPacket(l, st, 2);
}

static void onPacket(void *ctx, const uint8_t *p, int n) {
  Link &l = *(Link *)ctx;
  unsigned long now = millis();
  l.lastRxMs = now;
  switch (p[0]) {
    case PK_SYNC_RSP: {                       // E1: Wifi_Rig_CW と同じ同期処理 (10回の最小値)
      uint64_t phoneMs = 0;
      for (int i = 0; i < 8; i++) phoneMs = (phoneMs << 8) | p[1 + i];
      int64_t offset = (int64_t)phoneMs - (int64_t)now;
      if (l.syncCollecting) {
        if (l.syncSampleIndex < SYNC_SAMPLE_COUNT) l.syncOffsets[l.syncSampleIndex++] = offset;
        if (l.syncSampleIndex >= SYNC_SAMPLE_COUNT) {
          int64_t minOff = l.syncOffsets[0];
          for (int i = 1; i < SYNC_SAMPLE_COUNT; i++) if (l.syncOffsets[i] < minOff) minOff = l.syncOffsets[i];
          l.delayOffsetMs = minOff;
          l.timeSynced = true;
          l.syncCollecting = false;
        } else {
          sendSyncRequest(l);                 // 集め終わるまで続けて要求
        }
      } else {
        l.delayOffsetMs = offset;
      }
      break;
    }
    case PK_WPM:                              // E2: 速度 (Wifi_Rig_CW と同じく保存する)
      if (p[1] >= 5 && p[1] <= 99 && p[1] != cfg.wpm) { cfg.wpm = p[1]; markSettingsChanged(true); }
      break;
    case PK_SWAP: {                           // E3: パドル入替
      uint8_t s = (p[1] == 0x01) ? 1 : 0;
      if (s != cfg.swap) { cfg.swap = s; markSettingsChanged(true); }
      break;
    }
    case PK_KEY_ON:                           // アプリのキーヤーからのキー (即時)
    case PK_KEY_OFF:
      appKey = (p[0] == PK_KEY_ON);
      break;
    case PK_PTT:                              // E4: 手動PTT
      manualPtt = (p[1] != 0);
      break;
    case PK_PARAM:                            // E5: 設定変更 → 拡張対応の全リンクへ通知
      if (setParam(p[1], (p[2] << 8) | p[3])) {
        for (Link *o : links) if (o->ext && o->timeSynced) sendParam(*o, p[1]);
      }
      break;
    case PK_HELLO:                            // E6: 拡張モード開始 + 状態をまとめて返す
      l.ext = true;
      sendAllState(l);
      break;
    case PK_SAVE:                             // E8: すぐ保存
      saveSettings(); saveDueMs = 0;
      break;
  }
}

static int getParam(uint8_t id) {
  switch (id) {
    case PID_WPM:      return cfg.wpm;
    case PID_TONE_HZ:  return cfg.toneHz;
    case PID_TX_LEVEL: return cfg.txLevel;
    case PID_RX_GAIN:  return cfg.rxGain;
    case PID_KEY_MODE: return cfg.keyMode;
    case PID_PTT_MODE: return cfg.pttMode;
    case PID_PTT_LEAD: return cfg.pttLead;
    case PID_PTT_HANG: return cfg.pttHang;
    case PID_SWAP:     return cfg.swap;
    case PID_SPK_OUT:  return cfg.spkOut & 1;
  }
  return 0;
}

static bool setParam(uint8_t id, int v) {
  switch (id) {
    case PID_WPM:      cfg.wpm     = constrain(v, 5, 99);      break;
    case PID_TONE_HZ:  cfg.toneHz  = constrain(v, 300, 1500);  break;
    case PID_TX_LEVEL: cfg.txLevel = constrain(v, 0, 127);     break;
    case PID_RX_GAIN:  cfg.rxGain  = constrain(v, 0, 127);     break;
    case PID_KEY_MODE: cfg.keyMode = constrain(v, 0, 4);       break;
    case PID_PTT_MODE: cfg.pttMode = constrain(v, 0, 2);       break;
    case PID_PTT_LEAD: cfg.pttLead = constrain(v, 0, 250);     break;
    case PID_PTT_HANG: cfg.pttHang = constrain(v, 0, 5000);    break;
    case PID_SWAP:     cfg.swap    = v ? 1 : 0;                break;
    case PID_SPK_OUT:  cfg.spkOut  = (uint8_t)(0x80 | (v ? 1 : 0)); break;   // 次の USB 接続から
    default: return false;
  }
  markSettingsChanged(true);
  return true;
}

// =============================================================================
// 設定 (EEPROM)
// =============================================================================
static void loadSettings() {
  SettingsEEPROM s;
  EEPROM.get(0, s);
  if (s.magic != SETTINGS_MAGIC) { cfg = DEFAULT_SETTINGS; saveSettings(); return; }
  cfg = s;
  cfg.wpm     = constrain(cfg.wpm, 5, 99);
  cfg.toneHz  = constrain(cfg.toneHz, 300, 1500);
  cfg.txLevel = constrain(cfg.txLevel, 0, 127);
  cfg.rxGain  = constrain(cfg.rxGain, 0, 127);
  cfg.keyMode = constrain(cfg.keyMode, 0, 4);
  cfg.pttMode = constrain(cfg.pttMode, 0, 2);
  cfg.pttLead = constrain(cfg.pttLead, 0, 250);
  cfg.pttHang = constrain(cfg.pttHang, 0, 5000);
  cfg.swap    = cfg.swap ? 1 : 0;
  if ((cfg.spkOut & 0x80) == 0) { cfg.spkOut = 0x80; saveSettings(); }   // 1.07 以前の値 → OFF
  else cfg.spkOut = (uint8_t)(0x80 | (cfg.spkOut & 1));
}

static void saveSettings() {
  cfg.magic = SETTINGS_MAGIC;
  EEPROM.put(0, cfg);
  EEPROM.commit();
}

static void markSettingsChanged(bool save) {
  cfgVersion = cfgVersion + 1;
  if (save) saveDueMs = millis() + 3000;     // 3 秒変更がなければ保存
}

// =============================================================================
// ボタン : 短押し = キーモード切替 / 1 秒長押し = PTT 自動 ⇔ OFF(VOX)
// =============================================================================
static void handleButton() {
  if (M5.BtnA.wasClicked()) {
    static const uint8_t order[] = {KM_AUTO, KM_STRAIGHT, KM_IAMBIC_A, KM_IAMBIC_B};
    int idx = 0;
    for (int i = 0; i < 4; i++) if (order[i] == cfg.keyMode) idx = i;
    setParam(PID_KEY_MODE, order[(idx + 1) % 4]);
    for (Link *o : links) if (o->ext && o->timeSynced) sendParam(*o, PID_KEY_MODE);
  }
  if (M5.BtnA.wasHold()) {
    setParam(PID_PTT_MODE, cfg.pttMode == PTT_AUTO ? PTT_OFF : PTT_AUTO);
    for (Link *o : links) if (o->ext && o->timeSynced) sendParam(*o, PID_PTT_MODE);
  }
}

// =============================================================================
// LED / 画面
//   LED (AtomS3 Lite): オレンジ点滅=アプリ待ち, 青(暗)=接続中, 青=キー, 赤=送信(PTT),
//                      緑=受信音あり(明るさ=大きさ), 紫の速い点滅=受信入力の電圧異常(G5 が 0V/3.3V)
//   画面 (AtomS3 / AtomS3R): モード・速度・接続・送信状態
// =============================================================================
static void setLed(uint8_t r, uint8_t g, uint8_t b) {
  if (!hasLed) return;
  pixels.setPixelColor(0, pixels.Color(r, g, b));
  pixels.show();
}

static const char *keyModeName(uint8_t m) {
  switch (m) {
    case KM_AUTO:     return straightNow ? "AUTO:STR" : "AUTO:IA";
    case KM_STRAIGHT: return "STRAIGHT";
    case KM_IAMBIC_A: return "IAMBIC A";
    case KM_IAMBIC_B: return "IAMBIC B";
    default:          return "APP ONLY";
  }
}

static void updateIndicators() {
  unsigned long now = millis();
  bool synced = linkCdc.timeSynced || linkMidi.timeSynced;

  if (hasLed) {
    static uint32_t lastColor = 0xFFFFFFFF;
    uint32_t c;
    uint16_t m = rxMean, pp = rxP2P;
    bool biasBad = (m < 300 || m > 3800);              // G5 が 0 V / 3.3 V に張り付いている
    if (pttOn)            c = toneOn ? 0xFF0000 : 0x400000;
    else if (sideKey)     c = 0x0000FF;
    else if (biasBad)     c = ((now / 250) % 2) ? 0xFF00FF : 0x000000;   // 紫の速い点滅 = 受信入力の配線/バイアス異常
    else if (pp > 100) {                               // 受信音あり: 緑 (大きいほど明るい)
      uint32_t g = 20 + (pp - 100) / 3; if (g > 255) g = 255;
      c = g << 8;
    }
    else if (synced)      c = 0x000014;
    else                  c = ((now / 500) % 2) ? 0xFF7800 : 0x000000;
    if (c != lastColor) { lastColor = c; setLed(c >> 16, (c >> 8) & 0xFF, c & 0xFF); }
  }
}

// 画面 (AtomS3 / AtomS3R) : 0.1 秒ごとに、内容が変わったときだけ描き直す
static void displayTask(void *) {
  static String lastText;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    char line[160];
    const char *pm = cfg.pttMode == PTT_AUTO ? "PTT AUTO" : (cfg.pttMode == PTT_MANUAL ? "PTT APP" : "PTT OFF");
    const char *lk = linkMidi.timeSynced ? (linkCdc.timeSynced ? "MIDI+CDC" : "MIDI") : (linkCdc.timeSynced ? "CDC" : "----");
    snprintf(line, sizeof line, "%s|%d|%s|%s|%s|%d|%d", keyModeName(cfg.keyMode), cfg.wpm, pm, lk,
             uac_mic_streaming() ? "RX AUDIO" : "", pttOn, totLock);
    String t(line);
    if (t == lastText) continue;
    lastText = t;
    auto &d = M5.Display;
    int w = d.width();
    d.fillScreen(pttOn ? TFT_RED : TFT_BLACK);
    d.setTextColor(TFT_WHITE, pttOn ? TFT_RED : TFT_BLACK);
    d.setTextDatum(top_center);
    d.setFont(&fonts::Font2);
    d.drawString(FW_NAME, w / 2, 2);
    d.setFont(&fonts::Font4);
    d.drawString(String(cfg.wpm) + " WPM", w / 2, 22);
    d.setFont(&fonts::Font2);
    d.drawString(keyModeName(cfg.keyMode), w / 2, 52);
    d.drawString(pm, w / 2, 70);
    d.drawString(String("APP ") + lk, w / 2, 88);
    if (totLock) d.drawString("TOT!", w / 2, 106);
    else if (uac_mic_streaming()) d.drawString("RX AUDIO", w / 2, 106);
  }
}
