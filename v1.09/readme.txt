F2A Keyer Link  Ver1.09
JI1ORE  2026/12/29
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

スマホと FM ハンディ機を USB ケーブル1本でつなぎ、電鍵やパドルで F2A(FM のトーンによる CW)を
打つためのインターフェースです。専用基板と M5Stack ATOM S3 Lite で動きます。

★ 専用基板「F2A Keyer Link」が必要です。ATOM S3 Lite だけでは使えません。
★ 対応アプリ: F2A Keyer 1.10 以降 / Wifi_Rig_CTRL v5.02 以降 (iPhone・iPad・Android)

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
●できること
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
・縦振れ電鍵、パドル(キーヤー内蔵。Iambic A / B、5〜99 WPM)
・送信トーンを本体で作り、リグのマイク端子へ送ります
・PTT を自動で ON / OFF します
・リグの受信音をスマホへ送ります(アプリでデコードやモニターができます)
・サイドトーンはスマホのスピーカーから鳴ります
USB は「MIDI + マイク」として動くので、ドライバーは要りません。

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
●書き込み
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
ファイル: F2A_Keyer_Link_v1.09.bin  (書き込みアドレス 0x0)
1. リグのケーブルを外しておきます。
2. ATOM S3 Lite を PC につなぎ、横のリセットボタンを約2秒押して離します(LED が緑に光ります)。
3. M5Stack の WebBurner (https://burner.m5stack.com) か M5Burner で「F2A Keyer Link」を選んで書き込みます。
4. リセットボタンを短く押すか、USB ケーブルを抜き差しします。LED がオレンジに点滅すれば成功です。
※ このファームはシリアルポートとして見えないので、次に書き込むときも毎回 2 の操作が必要です。

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
●つなぎ方
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
  RIG ジャック (4極 3.5mm。八重洲のハンディ機の配列)
    先端=スピーカー / リング1=未接続 / リング2=マイク・PTT / 根元=GND
  KEY ジャック (3極 3.5mm)
    先端=短点(縦振れ電鍵はここ) / リング=長点 / 根元=GND

※ リグのケーブルを KEY に挿さないでください。PTT が入ったままになります。
※ FT5D で動作を確認しています。ほかのリグは、端子の配列を確かめてからつないでください。

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
●使い方
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
1. リグのアンテナ端子にダミーロードをつなぎ、出力を最小にします(最初の確認のとき)。
2. リグを RIG、電鍵を KEY につなぎます。
3. データ通信のできる USB ケーブルでスマホにつなぎ、アプリを開きます。
   Link を同時に使えるアプリは1つだけです。使わないほうのアプリは終了してください。
4. LED が暗い青になれば使えます。電鍵を打つと PTT が入り、トーンが送信されます。
送信レベル、受信ゲイン、トーン、PTT の動作、キーの種類は F2A Keyer の設定画面で変えられます。

  LED
    オレンジの点滅   アプリを待っている
    暗い青           アプリとつながっている
    青               キー ON
    赤               送信中 (PTT ON)
    緑               受信音が入っている (音が大きいほど明るい)
    紫の速い点滅     受信入力の異常。基板のはんだ付けを確認

  本体のボタン
    短く押す         キーの種類: 自動 → 縦振れ → Iambic A → Iambic B
    1秒以上押す      PTT 自動 ⇔ PTT なし (リグの VOX を使う)

  「自動」は、モノラルプラグなら縦振れ電鍵、ステレオプラグならパドルと判断します。
  電鍵を替えるときは、USB を抜いてから差し替えてください。

●安全のための動作
・キーを3秒以上押し続けると、送信を止めます。離すと戻ります。
・送信が3分続くと止まります。
・USB が抜けたり、アプリの応答が約6秒途絶えたりすると、アプリからの送信を止めます。

●初期設定
  速度 20 WPM / トーン 700 Hz / 送信レベル 25 / 受信ゲイン 32 (等倍)
  PTT 自動 (PTT ON からトーンまで 40 ms、最後のトーンから OFF まで 600 ms)

━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
English
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
F2A Keyer Link connects a phone to an FM handheld radio with one USB cable, so you can send F2A
(CW by tone over FM) with a straight key or a paddle.

* The F2A Keyer Link board is required. An ATOM S3 Lite alone will not work.
* Apps: F2A Keyer 1.10 or later, or Wifi_Rig_CTRL v5.02 or later (iPhone, iPad, Android)

Features
- Straight key or paddle, with a built-in keyer (Iambic A / B, 5-99 WPM)
- Makes the TX tone and feeds it to the microphone input of the radio
- Switches PTT automatically
- Sends the received audio of the radio to the phone for decoding and monitoring
- The sidetone comes from the phone speaker
It appears as a USB MIDI device and a microphone, so no driver is needed.

Flashing (write F2A_Keyer_Link_v1.09.bin to 0x0)
1. Unplug the radio.
2. Connect the ATOM S3 Lite to a PC, hold the side reset button for about 2 seconds and release it (green LED).
3. Write "F2A Keyer Link" with WebBurner (https://burner.m5stack.com) or M5Burner.
4. Press the reset button briefly or replug USB. A blinking orange LED means success.
Repeat step 2 every time you flash: this firmware does not show up as a serial port.

Connections
- RIG (4-pole 3.5 mm, Yaesu handheld wiring): tip = speaker, ring 1 = not used, ring 2 = MIC/PTT, sleeve = GND
- KEY (3-pole 3.5 mm): tip = dit (straight key here), ring = dah, sleeve = GND
- Do not plug the radio into KEY: PTT will stay on.
- Tested with the Yaesu FT5D. Check the wiring before using another radio.

Using it
1. For the first test, use a dummy load and minimum power.
2. Connect the radio to RIG and the key to KEY.
3. Connect the phone with a USB cable that carries data and open the app. Only one app can use the Link at a time.
4. A dim blue LED means it is ready.

LED: blinking orange = waiting for the app, dim blue = connected, blue = key down, red = transmitting,
green = received audio, fast blinking purple = problem on the audio input (check the soldering)

Button: short press = key type (Auto, Straight, Iambic A, Iambic B)
        1 second or longer = PTT auto / no PTT (use the VOX of the radio)

Safety: key-down is cut after 3 seconds and transmission after 3 minutes. If USB is unplugged or the app
stops responding for about 6 seconds, keying from the app stops.
