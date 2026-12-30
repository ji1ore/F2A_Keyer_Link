# Licenses / ライセンス表記

## F2A Keyer Link について / About

**F2A Keyer Link (ファームウェア / firmware)**  
Copyright (c) 2026 JI1ORE  
Private use. All rights reserved.

このファームウェア本体（`ソースコード/src`、`test`、`tools` のソースコード）は独自ライセンスです。
ソースコードは閲覧のために公開していますが、著作権は作者が保持します。
無断での再利用・改変・再配布は許可しません。
ビルド済みのファームウェア（`F2A_Keyer_Link_v1.09.bin`）は、F2A Keyer Link 基板で使う目的に限り、自由に書き込んで使えます。

The firmware itself (the source code in `ソースコード/src`, `test` and `tools`) is under a proprietary license.
The source code is published for reference; the author keeps the copyright.
Reuse, modification and redistribution without permission are not allowed.
The prebuilt firmware (`F2A_Keyer_Link_v1.09.bin`) may be flashed and used freely with the F2A Keyer Link board.

---

## オープンソースコンポーネント / Open source components

ビルド済みのファームウェアには、以下のオープンソースソフトウェアが含まれています（ビルド時に PlatformIO が取得します。このリポジトリには含みません）。
The prebuilt firmware contains the following open source software (fetched by PlatformIO at build time; not included in this repository).

| コンポーネント / Component | 用途 / Use | ライセンス / License | ソース / Source |
|---|---|---|---|
| Arduino core for ESP32 (arduino-esp32 3.1.0) | フレームワーク / framework | LGPL-2.1 | https://github.com/espressif/arduino-esp32 |
| ESP-IDF 5.3 | 下回り (FreeRTOS、ドライバ) / SDK | Apache-2.0 (同梱部品はそれぞれのライセンス) | https://github.com/espressif/esp-idf |
| TinyUSB | USB (MIDI・オーディオ) | MIT | https://github.com/hathach/tinyusb |
| M5Unified | 本体のボタン・画面・電源 | MIT | https://github.com/m5stack/M5Unified |
| M5GFX | 画面 (AtomS3 / AtomS3R) | MIT | https://github.com/m5stack/M5GFX |
| Adafruit NeoPixel | LED (AtomS3 Lite) | LGPL-3.0 | https://github.com/adafruit/Adafruit_NeoPixel |
| pioarduino platform-espressif32 53.03.10 | ビルド環境 / build platform | Apache-2.0 | https://github.com/pioarduino/platform-espressif32 |

LGPL のライブラリ（arduino-esp32、Adafruit NeoPixel）は変更せずに使っています。
このファームウェアのソースコードと `platformio.ini` を公開しているので、ライブラリを差し替えて作り直すことができます。

The LGPL libraries (arduino-esp32, Adafruit NeoPixel) are used unmodified.
Because the source code and `platformio.ini` of this firmware are published, the firmware can be rebuilt with replaced libraries.

各ライセンスの全文は、上のソースのリポジトリにあります。
The full text of each license is in the source repository listed above.
