# F2A Keyer Link Ver1.09 ソースコード

AtomS3 系 (ESP32-S3) と専用基板「F2A Keyer Link」(ATOM RIG IF) で、
**パドル/縦振り電鍵 → F2A トーン + PTT をリグへ**、**リグの受信音をスマホへ** 送るためのファームウェアです。
スマホとは USB-C 1 本でつなぎ、サイドトーンと受信音のモニターはスマホのスピーカーから鳴ります。

利用者向けの説明 (書き込み・つなぎ方・LED・ボタン) は、一つ上のフォルダの `readme.txt` にあります。
この文書は、ソースからビルドする人・アプリ側を作る人向けです。

| 項目 | 内容 |
|---|---|
| 対応本体 | AtomS3 Lite (動作確認済み)。AtomS3 / AtomS3R / Atom VoiceS3R も同じピン配置で動く想定 |
| 基板 | F2A Keyer Link (ATOM RIG IF v0.5 以降)。J1 RIG = 八重洲ハンディ機の配列、J2 KEY |
| USB の中身 | **USB MIDI** (キー・設定) + **USB マイク** 48 kHz / 16 bit / モノラル (受信音)。ドライバー不要 |
| USB の ID | VID 0x303A (Espressif) / PID 0x4018 (TinyUSB の MIDI + オーディオの既定値) / 製品名「F2A Keyer Link」 |
| 対応アプリ | F2A Keyer 1.10 以降 / Wifi_Rig_CTRL v5.02 以降 (iPhone・iPad・Android) |
| フレームワーク | PlatformIO + pioarduino 53.03.10 (Arduino-ESP32 3.1.0)。Wifi_Rig_CW の S3 版と同じ |

## 1. 動き

```
パドル/電鍵 ─▶ キーヤー ─▶ 安全タイマー ─▶ PTT 制御 ─┬▶ G38 PTT (PC817 → R10 → MIC 線)
                 ▲                                  └▶ G6  F2A トーン (PDM 48 kHz) ─▶ RC フィルタ ─▶ リグ MIC
アプリのキー(01/00) ┘
キーヤー出力 ─▶ Wifi_Rig_CW と同じキーパケット ─▶ (USB MIDI) ─▶ スマホ ─▶ サイドトーン (スマホのスピーカー)
リグ SP ─▶ G5 ADC 48 kHz ─▶ 直流分除去・ゲイン ─▶ USB マイク ─▶ スマホ (デコード・受信音モニター)
```

* キーヤーは Wifi_Rig_CW DUALKEY と同じ Iambic Mode A (1 短点 = 1200 / WPM ms、5〜99 WPM)。Mode B、縦振りも選べます。
* キーパケットは Wifi_Rig_CW と同じ形式・同じ時刻同期 (E0/E1 の 10 回の最小値、fixedDelay 100 ms) を、USB MIDI の SysEx に入れて送ります。
* USB マイクのパケットは 1 ms ごとに常に 48 サンプル (スマホ側の USB の時計に合わせる) です。
  ADC の時計とのずれ (0.1〜0.3 % 程度) は `rate_adapt` で、バッファの量からゆっくり決めた一定の比で直線補間して吸収します。
  (Ver1.05 までの「溜まりすぎたら 1 サンプル間引く」方式は、間引いている間だけ音程が 2 % 上がり、トーンが揺らいで聞こえました)
* CDC シリアルは既定では入れていません (`F2A_USE_CDC=1` でビルドしたときだけ)。CDC + MIDI + マイクの組み合わせでは、
  ESP32-S3 の USB ドライバの FIFO 割り当てがずれて、Android で受信音が出ませんでした。

### ピン (AtomS3 のヘッダ)

| ピン | 用途 |
|---|---|
| G5 | 受信音 ADC (J1 先端 → R1 10k → C1 1µ → R3/R4 でバイアス 約 1.65 V → R2 1k → G5、C2 100n) |
| G6 | F2A トーン (I2S0 PDM) → 2 段 RC → R5/R6 分圧 → C3 → MIC 線 |
| G7 / G8 | 短点 (KEY 先端) / 長点 (KEY リング) |
| G38 | PTT (R7 → PC817 → R10 → MIC 線を GND へ) |
| G35 / G41 | LED (WS2812) / ボタン (AtomS3 Lite) |

### ハードウェアの注意

* **R10 (PTT で MIC 線を下げる抵抗)**: 八重洲 FT5D は MIC 線を十分下げないと送信に入りません。4.7 kΩ では入らず、**1 kΩ** で入ることを確認しています。
  ID-51 は 4.7 kΩ でも動きます。R10 を下げるとトーンも小さくなるので、リグのマイクゲインと送信レベルで合わせてください。
* **R5**: 送信レベルの初期値 25 は R5 = 10 kΩ の基板向けです。
* **KEY ジャックにリグのケーブルを挿すと**、KEY の R2 が GND なので MIC 線が GND に落ち、PTT が入ったままになります。

## 2. ビルドと書き込み

### PlatformIO
このフォルダを VS Code の PlatformIO で開き、Build / Upload します。

* `platformio.ini` は `ARDUINO_USB_MODE=0` (TinyUSB) / `ARDUINO_USB_CDC_ON_BOOT=0`、分割は `default_8MB.csv` (PlatformIO 標準) です。
* ライブラリ (Adafruit NeoPixel / M5Unified / M5GFX) は `lib_deps` からビルドのときに取得します。
* このファームはシリアルポートとして見えません。書き込むときは毎回、**横のリセットボタンを約 2 秒押して**ダウンロードモード (LED 緑) にしてください。

### 配布用の 1 ファイル (0x0 に書く bin) を作る
```
esptool --chip esp32s3 elf2image --flash-mode dio --flash-freq 80m --flash-size 8MB -o firmware.bin firmware.elf
esptool --chip esp32s3 merge-bin -o F2A_Keyer_Link_v1.09.bin --flash-mode dio --flash-freq 80m --flash-size 8MB \
  0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```
(bootloader.bin / partitions.bin は `.pio/build/<env>/`、boot_app0.bin は Arduino-ESP32 の `tools/partitions/` にあります)

### 変えてはいけないもの
* **製品名「F2A Keyer Link」** (`FW_NAME`)。PID 0x4018 はほかの機器と重なるので、アプリは製品名で見分けています。
* PID に 0x1001 / 0x4001 / 0x0002 / 0x8000 は使わないこと (Wifi_Rig_CTRL がシリアル機器として開くため)。

## 3. 操作と安全機能

| 操作 | 動作 |
|---|---|
| ボタン 短押し | キーモード: AUTO → STRAIGHT → IAMBIC A → IAMBIC B |
| ボタン 1 秒以上 | PTT 自動 ⇔ PTT OFF (リグの VOX を使う) |
| 起動時に KEY にモノラルプラグ (長点側が GND) | AUTO のとき、すぐ縦振り扱い |

* AUTO: パドルとして Mode A。長点側が 3 秒以上 LOW のままならモノラルプラグと判断して縦振りに切り替えます。
  運用中にプラグを差し替えると判断までの 3 秒間は長点が出続けるので、差し替えは USB を抜いてから。
* LED (AtomS3 Lite): オレンジ点滅 = アプリ待ち / 暗い青 = 接続中 / 青 = キー / 赤 = 送信中 (PTT、トーン中は明るい) /
  緑 = 受信音あり (大きいほど明るい) / 紫の速い点滅 = 受信入力のバイアス異常 (配線・はんだ付けを確認)。
* 画面付き (AtomS3 / AtomS3R): 速度、キーモード、PTT モード、接続状態、送信中は背景が赤。

安全機能:
* キー押しっぱなし 3 秒で強制 OFF (Wifi_Rig_CW の MAX_ON_DURATION と同じ)。離すと復帰。
* PTT 連続 3 分で送信停止 (TOT)。キーと手動 PTT を全部離すと復帰。
* USB が抜けた / アプリの同期応答が 6 秒途絶えた → アプリのキーと手動 PTT を解除。

### 初期設定 (EEPROM、変更の約 3 秒後に保存)

| 設定 | 値 | メモ |
|---|---|---|
| 速度 | 20 WPM | |
| トーン | 700 Hz | アプリが自分のトーン設定を送ってくる |
| 送信レベル | 25 / 127 | R5 = 10 kΩ の基板向け |
| 受信ゲイン | 32 (= ×1) | 127 (約 4 倍) だと受信音が振り切れて歪んだ |
| PTT | AUTO、リード 40 ms、ハング 600 ms | ハングはアプリが「VOX 保持時間」を送ってくる |
| USB スピーカー | なし | 下の「設定 ID 10」参照 |

## 4. パケット仕様

### 4.1 Wifi_Rig_CW と同じもの

| 方向 | バイト列 | 意味 |
|---|---|---|
| Atom → スマホ | `E0 t3 t2 t1 t0` | 時刻同期要求 (Atom の millis)。1.5 秒ごと、同期中は応答のたびに続けて送る |
| スマホ → Atom | `E1 s7 … s0` | 同期応答 (スマホの時刻 ms、ビッグエンディアン 8 バイト) |
| Atom → スマホ | `01 01 o7 … o0` / `00 01 o7 … o0` | キー ON / OFF (キーヤー出力)。o = 実行予定時刻 (スマホ時計 + 100 ms) |
| 双方向 | `E2 w` | 速度 WPM (5〜99) |
| スマホ → Atom | `E3 0/1` | パドル左右入替 |

* 時刻のずれは Atom が測ります (10 回の応答の最小値)。キーパケットはそれが終わってから送ります。
* アプリは最初の `E0` を受けた時点で「接続」と扱ってかまいません (Atom がすでに同期済みのときは `E0` が 1.5 秒ごとにしか来ないため、10 回待つと約 15 秒かかります)。

### 4.2 F2A Keyer Link の拡張

アプリが `E6` を送るまで、Atom からは `E5`/`E7`/`E9`/`EA` を送りません (旧アプリが誤解釈しないように)。

| 方向 | バイト列 | 意味 |
|---|---|---|
| スマホ → Atom | `01 xx 8バイト` / `00 xx 8バイト` | **アプリのキーヤーからのキー** ON / OFF。すぐに実行 (時刻は無視)。Atom からは返さない |
| スマホ → Atom | `E4 0/1` | 手動 PTT (MANUAL 用。AUTO でも ON にすれば PTT が入る) |
| スマホ → Atom | `E5 id vh vl` | 設定変更 (16 bit) |
| スマホ → Atom | `E6` | 拡張開始 + 状態を全部返してもらう |
| スマホ → Atom | `E8` | すぐ保存 |
| Atom → スマホ | `E4 0/1` | PTT の状態 |
| Atom → スマホ | `E5 id vh vl` | 設定値 (E6 の応答、変更時、本体ボタン操作時) |
| Atom → スマホ | `E7 maj min` | ファームのバージョン (1.09 → `E7 01 09`) |
| Atom → スマホ | `E9 flags` | bit0 = 縦振り判定中、bit1 = TOT 作動中 |
| Atom → スマホ | `EA` + 11 バイト | 0.5 秒ごと: 受信 ADC の平均 (2)、振れ幅 (2)、USB マイクの 1 秒あたりパケット数 (2)、アンダーラン数 (2)、SET_INTERFACE 回数 (1)、Alternate Setting (1)、ホストのサンプルレート kHz (1) |

設定 ID:

| id | 名前 | 範囲 |
|---|---|---|
| 1 | WPM | 5〜99 |
| 2 | トーン周波数 Hz | 300〜1500 |
| 3 | 送信レベル | 0〜127 |
| 4 | 受信ゲイン | 0〜127 (32 = ×1) |
| 5 | キーモード | 0 AUTO / 1 STRAIGHT / 2 IAMBIC A / 3 IAMBIC B / 4 パドル無効 (アプリのみ) |
| 6 | PTT モード | 0 AUTO / 1 MANUAL (アプリの E4 だけ) / 2 OFF (VOX) |
| 7 | PTT リード ms | 0〜250 (PTT ON からトーンまで) |
| 8 | PTT ハング ms | 0〜5000 (最後のトーンから PTT OFF まで) |
| 9 | パドル入替 | 0 / 1 |
| 10 | USB スピーカー | 0 / 1 (既定 0)。1 にして USB をつなぎ直すと、スマホ → Atom の音声出力が増え、手動 PTT 中だけ MIC 端子へ出す。**iPhone では「ヘッドフォン」扱いになり、サイドトーンと受信音モニターが iPhone のスピーカーから鳴らなくなる**ため、既定では使わない (対応アプリもない) |

### 4.3 USB MIDI での入れ方

上のパケット 1 つを SysEx 1 つにします。各バイトを上位 4 bit・下位 4 bit の 2 バイトに分けて並べます。

```
F0 7D 46 4C  [b0>>4] [b0&0F] [b1>>4] [b1&0F] …  F7
   │  └─┴── 'F' 'L'
   └── 非商用 ID
例: E6           → F0 7D 46 4C 0E 06 F7
例: E2 14 (20WPM) → F0 7D 46 4C 0E 02 01 04 F7
```

### 4.4 アプリ側のポイント (F2A Keyer の実装)

* 接続: iOS は CoreMIDI、Android は `android.media.midi` で、製品名「F2A Keyer Link」の MIDI ポートを開く。
* 受信音: 入力に USB の「F2A Keyer Link」を選ぶ。Android は 8 kHz でも取れるが、モニターで聞く音は 48 kHz のまま取り、
  4 kHz の低域通過を通すと聞きやすい (ATOM の ADC の高い「シャー」が落ちる)。
* 接続中は、ケーブルへのトーン出力・VOX 対策 (最初の符号を延ばす・前置き音) をやめ、サイドトーンだけスマホで鳴らす。
* アプリのキーヤー (文字送信・メモリ・CQ) の打鍵は、音が実際に鳴る頃 + 15 ms に `01 01 …` / `00 01 …` で送る。外部キー (ATOM のパドル) の打鍵は送り返さない。
* Android: USB の MIDI 機器に反応するほかのアプリ (Tasker の MIDI 機能など) が透明な画面を出して、タッチを受け付けなくなることがある。
  アプリ側で `USB_DEVICE_ATTACHED` を受け (VID 0x303A + 製品名)、「常にこのアプリで開く」を選んでもらうと防げる。

## 5. 動作確認ツール

`tools/f2alink_test.py` (Mac): アプリなしで同期・キー・PTT・設定・受信入力のレベルを確認できます。
```
pip3 install mido python-rtmidi
python3 tools/f2alink_test.py              # パドルを打つと KEY ON / OFF (ms)、PTT、受信入力 (EA) を表示
python3 tools/f2alink_test.py --set 3 40   # 送信レベルを 40 に (id は上の表)
python3 tools/f2alink_test.py --cq         # アプリ側キーで CQ を 1 回送信 (実際に電波が出ます。ダミーロードで)
```
受信音は Mac の「サウンド」設定の入力に「F2A Keyer Link」が出るので、QuickTime の録音などでも確認できます。

## 6. ファイル

| ファイル | 内容 |
|---|---|
| `src/main.cpp` | 本体 (setup/loop、キーヤー・トーン・受信音・画面の各タスク、パケット処理、EEPROM) |
| `src/keyer.c/.h` | キーヤー (Mode A/B、縦振り、モノラルプラグ自動判定、入替) |
| `src/txctl.c/.h` | PTT 制御 (リード用ディレイライン、ハング、TOT) |
| `src/proto.c/.h` | パケット分解・SysEx 変換 |
| `src/uac_mic.c/.h` | USB マイク (UAC1) と、任意の USB スピーカーを Arduino の TinyUSB に追加するクラスドライバ |
| `src/rate_adapt.c/.h` | ADC と USB の時計のずれを一定の比で吸収する直線補間 |
| `test/` | PC で動くテスト (例 `gcc -I../src test_keyer.c ../src/keyer.c -lm`)。全部 PASS |
| `tools/f2alink_test.py` | 動作確認ツール |

## 7. 実装のメモ

* Arduino-ESP32 3.x のプリビルド TinyUSB には Audio クラスが入っていないため、`usbd_app_driver_get_cb` で最小のクラスドライバを追加しています。
* ESP32-S3 の USB ドライバ (dcd_dwc2) は `edpt_activate` のたびに送信 FIFO の番号を順に割り当てるので、
  iso エンドポイントは `open()` で 1 回だけ有効化し、SET_INTERFACE では有効化・閉じるをしません。
* `millis()` の差は符号付きで比べています (受信処理の中で時刻が進むと、符号なしの差が桁あふれしてリンクが数秒ごとに切れたため)。
* AtomS3 (画面付き) は IMU が G38/G39 の I2C につながっています。M5Unified の IMU を止めて G38 を PTT に戻していますが、
  起動直後の一瞬は I2C の信号が出ます。
* スマホが USB をサスペンドすると (画面ロックなど)、アプリのキーと手動 PTT は解除されます。

## 8. 確認状況

* Android (Pixel 7a) + FT5D / ID-51 で、パドル・縦振り・アプリからの送信・PTT・受信音 (デコード・モニター) を確認済み。
* iPhone・iPad は、頒布用基板での確認中です。

## 9. 版の履歴 (主なもの)

| 版 | 内容 |
|---|---|
| 1.09 | USB の PID を TinyUSB の既定値 0x4018 に変更 (1.08 までの 0x82F2 は他社製品の番号だったため)。最初の公開版 |
| 1.08 | USB スピーカー (設定 ID 10) を既定で使わないように |
| 1.07 | USB スピーカーを試験的に追加 |
| 1.06 | ADC と USB の時計のずれを一定の比で吸収 (トーンの揺らぎ・音程のずれを修正)。受信ゲインの初期値を 32 に |
| 1.05 | USB マイクのパケットをスマホの時計に合わせる |
| 1.03 | USB マイクを 48 kHz に (Android で受信音が出なかった問題を修正) |
| 1.02 | CDC シリアルを外す、`millis()` の桁あふれでリンクが切れる問題を修正 |
| 1.00 | 最初の版 |
