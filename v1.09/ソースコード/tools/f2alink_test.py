#!/usr/bin/env python3
"""
F2A Keyer Link の動作確認ツール (Mac / PC)   -- アプリを作る前の実機確認用

  pip3 install mido python-rtmidi
  python3 f2alink_test.py            # 時刻同期に応答して、パドルのキー・PTT を表示
  python3 f2alink_test.py --cq       # 接続後「CQ」を アプリ側キー(01/00) で 1 回送信する (送信します! ダミーロードで)
  python3 f2alink_test.py --set 2 600   # 設定変更の例: トーン 600 Hz (id は README 参照)

USB MIDI (SysEx) で F2A Keyer Link と同じパケットをやりとりする。
CDC (シリアル) で試すときは --serial /dev/tty.usbmodemXXXX (pyserial が必要)。
"""
import argparse, sys, time, threading

ID = [0x7D, 0x46, 0x4C]

def to_sysex(pkt):
    body = []
    for b in pkt:
        body += [b >> 4, b & 0x0F]
    return ID + body            # mido adds F0/F7

def from_sysex(data):
    data = list(data)
    if data[:3] != ID or (len(data) - 3) % 2:
        return None
    nib = data[3:]
    return bytes((nib[i] << 4) | nib[i + 1] for i in range(0, len(nib), 2))

class Link:
    def __init__(self, a):
        self.a = a
        self.lock = threading.Lock()
        self.synced = 0
        if a.serial:
            import serial
            self.ser = serial.Serial(a.serial, 115200, timeout=0.01)
            self.ser.dtr = True
            self.mode = "CDC"
        else:
            import mido
            ins = [n for n in mido.get_input_names() if "F2A" in n or "TinyUSB" in n]
            outs = [n for n in mido.get_output_names() if "F2A" in n or "TinyUSB" in n]
            if not ins or not outs:
                print("MIDI ポートが見つかりません:", mido.get_input_names()); sys.exit(1)
            self.mi = mido.open_input(ins[0]); self.mo = mido.open_output(outs[0])
            self.mode = "MIDI " + ins[0]
        self.buf = b""

    def send(self, pkt):
        with self.lock:
            if self.a.serial:
                self.ser.write(bytes(pkt))
            else:
                import mido
                self.mo.send(mido.Message("sysex", data=to_sysex(pkt)))

    def packets(self):
        if self.a.serial:
            self.buf += self.ser.read(256)
            out = []
            L = {0x00: 10, 0x01: 10, 0xE0: 5, 0xE2: 2, 0xE4: 2, 0xE5: 4, 0xE7: 3, 0xE9: 2, 0xEA: 5}
            while self.buf:
                n = L.get(self.buf[0], 0)
                if n == 0: self.buf = self.buf[1:]; continue
                if len(self.buf) < n: break
                out.append(self.buf[:n]); self.buf = self.buf[n:]
            return out
        out = []
        for m in self.mi.iter_pending():
            if m.type == "sysex":
                p = from_sysex(m.data)
                if p: out.append(p)
        return out

NAMES = {1: "WPM", 2: "TONE_HZ", 3: "TX_LEVEL", 4: "RX_GAIN", 5: "KEY_MODE", 6: "PTT_MODE",
         7: "PTT_LEAD", 8: "PTT_HANG", 9: "SWAP"}

def morse_cq(link, wpm):
    dit = 1.2 / wpm
    for ch in ["-.-.", "--.-"]:
        for e in ch:
            link.send([0x01, 0x01] + [0] * 8); time.sleep(dit * (3 if e == "-" else 1))
            link.send([0x00, 0x01] + [0] * 8); time.sleep(dit)
        time.sleep(dit * 2)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--serial")
    ap.add_argument("--cq", action="store_true")
    ap.add_argument("--set", nargs=2, type=int, metavar=("ID", "VALUE"))
    ap.add_argument("--seconds", type=float, default=0, help="この秒数で終了 (0=終了しない)")
    a = ap.parse_args()
    link = Link(a)
    print("接続:", link.mode, flush=True)
    t0 = time.time(); hello = False; done_cmd = False; key_on_at = None
    while True:
        if a.seconds and time.time() - t0 > a.seconds:
            print("終了 (同期応答 %d 回)" % link.synced); return
        for p in link.packets():
            h = p[0]
            if h == 0xE0:
                now = int(time.time() * 1000)
                link.send([0xE1] + list(now.to_bytes(8, "big")))
                link.synced += 1
                if link.synced == 10:
                    print("時刻同期 完了 (Wifi_Rig_CW と同じ 10 回)")
                    link.send([0xE6]); hello = True
            elif h in (0x00, 0x01):
                ms = int(time.time() * 1000)
                if h == 1: key_on_at = ms; print("KEY ON ", end="", flush=True)
                else:
                    d = ms - key_on_at if key_on_at else 0
                    print(f"OFF ({d} ms)")
            elif h == 0xE2: print("WPM", p[1])
            elif h == 0xE4: print("PTT", "ON" if p[1] else "OFF")
            elif h == 0xE5: print(f"param {NAMES.get(p[1], p[1])} = {(p[2] << 8) | p[3]}")
            elif h == 0xE7: print(f"firmware {p[1]}.{p[2]:02d}")
            elif h == 0xE9: print(f"status straight={p[1] & 1} tot={(p[1] >> 1) & 1}")
            elif h == 0xEA and len(p) >= 5:
                m = (p[1] << 8) | p[2]; pp = (p[3] << 8) | p[4]
                print(f"RX入力: 平均 {m} (約 {m * 3.1 / 4095:.2f} V)  振れ幅 {pp}")
        if hello and not done_cmd and time.time() - t0 > 1:
            done_cmd = True
            if a.set:
                i, v = a.set
                link.send([0xE5, i, (v >> 8) & 0xFF, v & 0xFF]); print("set", NAMES.get(i, i), v)
            if a.cq:
                print("アプリ側キーで CQ を送信します"); morse_cq(link, 20)
        time.sleep(0.002)

if __name__ == "__main__":
    main()
