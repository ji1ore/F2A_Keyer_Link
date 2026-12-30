// uac_mic.c - UAC1 microphone as an application class driver for the Arduino-ESP32 TinyUSB stack
//
// arduino-esp32 3.x のプリビルド TinyUSB には Audio クラスが入っていないため、
// TinyUSB の「アプリ側クラスドライバ」(usbd_app_driver_get_cb) として最小限のマイクを実装する。
//   * Interface Association + AudioControl(IT -> OT) + AudioStreaming(alt0 / alt1)
//   * Isochronous IN、1 ms ごとに常に 48 サンプル (ADC とのずれは rate_adapt で一定の比で読み出して吸収)
//
// 注意 (arduino-esp32 3.x の ESP32-S3 用 dcd_dwc2.c):
//   * IN の TX FIFO 番号は edpt_activate のたびに順番に払い出され、再利用されない。
//     Alternate Setting を切り替えるたびに activate すると数回で FIFO が尽きるので、
//     iso エンドポイントは open() で 1 回だけ activate し、以後は転送の開始/停止だけで扱う。
//   * CDC と一緒に使うと FIFO 番号と大きさの割り当てがずれるため、ファームは CDC を使わない
//     (MIDI = 端点1、このマイク = 端点2 で、FIFO 番号と大きさが一致する)。
#include "sdkconfig.h"
#include "soc/soc_caps.h"
#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_ENABLED

#include <string.h>
#include "esp32-hal-tinyusb.h"
#include "tusb.h"
#include "device/usbd_pvt.h"
#include "uac_mic.h"
#include "rate_adapt.h"

// ---- UAC1 constants (written out so that we do not depend on CFG_TUD_AUDIO) ----
#define AUD_CLASS            0x01
#define AUD_SUB_CONTROL      0x01
#define AUD_SUB_STREAMING    0x02
#define CS_INTERFACE         0x24
#define CS_ENDPOINT          0x25
#define AC_HEADER            0x01
#define AC_INPUT_TERMINAL    0x02
#define AC_OUTPUT_TERMINAL   0x03
#define AS_GENERAL           0x01
#define AS_FORMAT_TYPE       0x02
#define EP_GENERAL           0x01
#define REQ_SET_CUR          0x01
#define REQ_GET_CUR          0x81
#define REQ_GET_MIN          0x82
#define REQ_GET_MAX          0x83
#define REQ_GET_RES          0x84
#define EP_CTRL_SAMPLING     0x01

#define AS_LEN    (9 + 9 + 7 + 11 + 9 + 7)                     // AS alt0 + alt1 + CS general + format + EP + CS EP = 52
#define DESC_LEN_MIC (8 + 9 + 9 + 12 + 9 + AS_LEN)              // = 99  (マイクだけ)
#define DESC_LEN_SPK (8 + 9 + 10 + 12 + 9 + 12 + 9 + AS_LEN * 2)  // = 173 (マイク + スピーカー)
#define DESC_LEN_MAX DESC_LEN_SPK

static uint8_t s_itf_ac = 0xFF, s_itf_as = 0xFF, s_ep_in = 0;
// スピーカー (スマホ → ATOM、PTT ボタンの音声送信用)
static bool    s_spk_enabled = false;
static uint8_t s_itf_spk = 0xFF, s_ep_out = 0;
static uint8_t s_spk_alt = 0;
static volatile bool s_spk_streaming = false;
static uint8_t s_ep_out_desc[9];
static int16_t s_spk_pkt[UAC_EP_SIZE / 2];
#define SPK_RB 4096
static int16_t s_spk_rb[SPK_RB];
static volatile uint32_t s_spk_wr = 0, s_spk_rd = 0;
static volatile bool s_spk_primed = false;
static volatile uint32_t s_spk_pkts = 0;
static uint8_t s_alt = 0;
static uint8_t s_rhport = 0;
static volatile bool s_streaming = false;
static uint8_t s_ep_desc[9];                // copy of the iso endpoint descriptor for iso_activate
static uint8_t s_ctrl_buf[8];
static uint32_t s_cur_rate = UAC_RATE;

// ---- ring buffer (ADC task -> USB task) ----
#define RB_SIZE 4096                         // samples (85 ms at 48 kHz)
#define RB_TARGET (UAC_SPF * 20)             // keep ~20 ms queued (ADC の読み出しの揺れを吸収)
static int16_t s_rb[RB_SIZE];
static volatile uint32_t s_wr = 0, s_rd = 0;
static volatile bool s_primed = false;
static volatile uint32_t s_underrun = 0, s_overrun = 0;
static volatile uint32_t s_packets = 0, s_setitf = 0;
static int16_t s_pkt[UAC_EP_SIZE / 2];
static ra_t s_ra;
static bool s_ra_inited = false;
static int16_t rb_pop(void *c) { (void)c; int16_t v = s_rb[s_rd % RB_SIZE]; __sync_synchronize(); s_rd++; return v; }

static inline uint32_t rb_fill(void) { return s_wr - s_rd; }

void uac_mic_push(const int16_t *s, int n) {
    if (!s_streaming) return;
    for (int i = 0; i < n; i++) {
        if (rb_fill() >= RB_SIZE - 1) { s_overrun++; break; }
        s_rb[s_wr % RB_SIZE] = s[i];
        __sync_synchronize();
        s_wr++;
    }
}

bool uac_mic_streaming(void) { return s_streaming; }
uint32_t uac_mic_underruns(void) { return s_underrun; }
uint32_t uac_mic_overruns(void) { return s_overrun; }
uint32_t uac_mic_packets(void) { return s_packets; }
uint32_t uac_mic_setitf_count(void) { return s_setitf; }
uint32_t uac_mic_host_rate(void) { return s_cur_rate; }
uint8_t  uac_mic_alt(void) { return s_alt; }

// take 個のサンプルを n 個に詰める (take = n-1, n, n+1)。PC でテストできるように別関数にしている
void uac_pack(const int16_t *in, int take, int16_t *out, int n) {
    if (take == n) { memcpy(out, in, (size_t)n * 2); return; }
    if (take == n + 1) {                                 // 真ん中の 2 サンプルを平均して 1 つに
        int m = n / 2, o = 0;
        for (int i = 0; i < take; i++) {
            if (i == m) { out[o++] = (int16_t)(((int32_t)in[i] + in[i + 1]) / 2); i++; }
            else out[o++] = in[i];
        }
        return;
    }
    // take < n: 真ん中のサンプルを複製して埋める
    int m = take / 2, o = 0;
    for (int i = 0; i < take && o < n; i++) {
        out[o++] = in[i];
        if (i == m) while (o < n - (take - 1 - i)) out[o++] = in[i];
    }
    while (o < n) { out[o] = o ? out[o - 1] : 0; o++; }
}

static void send_packet(uint8_t rhport) {
    if (usbd_edpt_busy(rhport, s_ep_in)) return;   // a packet is still pending: s_pkt must stay untouched
    uint32_t fill = rb_fill();
    if (!s_ra_inited) { ra_init(&s_ra, (float)RB_TARGET); s_ra_inited = true; }
    if (!s_primed) {
        if (fill >= RB_TARGET) { s_primed = true; ra_reset(&s_ra); }
        else {                                      // 溜まるまでは無音 (始まりだけ)
            memset(s_pkt, 0, UAC_SPF * 2);
            if (usbd_edpt_xfer(rhport, s_ep_in, (uint8_t *)s_pkt, (uint16_t)(UAC_SPF * 2))) s_packets++;
            return;
        }
    }
    // パケットは常に 1 ms = 48 サンプル (= スマホ側の USB の時計に合わせる)。
    // ADC の時計とのずれは、バッファの量からゆっくり決めた一定の比 (1.000 前後) で直線補間して吸収する。
    // (以前の「溜まりすぎたら 1 パケットごとに 1 サンプル間引く」方式は、間引いている間だけ音が 2% 高くなり、
    //  トーンが揺らぐ・音程がずれる原因になった)
    if (ra_run(&s_ra, fill, rb_pop, NULL, s_pkt, UAC_SPF) < 0) {   // 足りない (通常は起きない)
        s_underrun++;
        memset(s_pkt, 0, UAC_SPF * 2);
        if (fill < UAC_SPF) s_primed = false;       // 溜め直してから再開
    }
    if (usbd_edpt_xfer(rhport, s_ep_in, (uint8_t *)s_pkt, (uint16_t)(UAC_SPF * 2))) s_packets++;
}

// ---- configuration descriptor part (called by the Arduino HAL at USB.begin) ----
static uint16_t put_as(uint8_t *d, uint8_t itf, uint8_t term, uint8_t ep, uint8_t ep_attr, uint8_t *ep_copy) {
    uint8_t a[AS_LEN] = {
        // AS alt 0 (no bandwidth)
        9, TUSB_DESC_INTERFACE, itf, 0, 0, AUD_CLASS, AUD_SUB_STREAMING, 0x00, 0x00,
        // AS alt 1 (streaming)
        9, TUSB_DESC_INTERFACE, itf, 1, 1, AUD_CLASS, AUD_SUB_STREAMING, 0x00, 0x00,
        // CS AS general: terminal link, delay 1, PCM
        7, CS_INTERFACE, AS_GENERAL, term, 0x01, 0x01, 0x00,
        // Type I format: 1 ch, 2 bytes, 16 bit, 1 frequency
        11, CS_INTERFACE, AS_FORMAT_TYPE, 0x01, 1, 2, 16, 1,
        (uint8_t)(UAC_RATE & 0xFF), (uint8_t)((UAC_RATE >> 8) & 0xFF), (uint8_t)((UAC_RATE >> 16) & 0xFF),
        // Standard iso endpoint (1 ms)
        9, TUSB_DESC_ENDPOINT, ep, ep_attr, U16_TO_U8S_LE(UAC_EP_SIZE), 1, 0, 0,
        // CS iso endpoint: sampling-frequency control
        7, CS_ENDPOINT, EP_GENERAL, 0x01, 0x00, 0x00, 0x00,
    };
    memcpy(ep_copy, a + AS_LEN - 16, 7);    // 7-byte (standard) endpoint descriptor for usbd_edpt_iso_activate
    ep_copy[0] = 7;
    memcpy(d, a, AS_LEN);
    return AS_LEN;
}

static uint16_t uac_load_descriptor(uint8_t *dst, uint8_t *itf) {
    uint8_t str = tinyusb_add_string_descriptor("F2A Keyer Link Audio");
    uint8_t ep = tinyusb_get_free_in_endpoint();
    TU_VERIFY(ep != 0);
    s_ep_in = (uint8_t)(0x80 | ep);
    s_itf_ac = *itf;
    s_itf_as = (uint8_t)(*itf + 1);
    if (s_spk_enabled) {
        uint8_t eo = tinyusb_get_free_out_endpoint();
        if (eo == 0) s_spk_enabled = false;
        else { s_ep_out = eo; s_itf_spk = (uint8_t)(*itf + 2); }
    }
    uint8_t d[DESC_LEN_MAX];
    uint16_t n = 0;
    uint8_t nitf = s_spk_enabled ? 3 : 2;
    uint16_t ac_total = s_spk_enabled ? (10 + 12 + 9 + 12 + 9) : (9 + 12 + 9);
    uint8_t hdr[] = {
        // Interface Association
        8, TUSB_DESC_INTERFACE_ASSOCIATION, s_itf_ac, nitf, AUD_CLASS, AUD_SUB_CONTROL, 0x00, str,
        // Standard AC interface
        9, TUSB_DESC_INTERFACE, s_itf_ac, 0, 0, AUD_CLASS, AUD_SUB_CONTROL, 0x00, str,
    };
    memcpy(d + n, hdr, sizeof hdr); n += sizeof hdr;
    if (s_spk_enabled) {
        uint8_t ach[] = { 10, CS_INTERFACE, AC_HEADER, 0x00, 0x01, U16_TO_U8S_LE(ac_total), 2, s_itf_as, s_itf_spk };
        memcpy(d + n, ach, sizeof ach); n += sizeof ach;
    } else {
        uint8_t ach[] = { 9, CS_INTERFACE, AC_HEADER, 0x00, 0x01, U16_TO_U8S_LE(ac_total), 1, s_itf_as };
        memcpy(d + n, ach, sizeof ach); n += sizeof ach;
    }
    uint8_t terms[] = {
        // IT 1: microphone (= リグの受信音), 1 ch
        12, CS_INTERFACE, AC_INPUT_TERMINAL, 0x01, 0x01, 0x02, 0x00, 1, 0x00, 0x00, 0x00, 0x00,
        // OT 2: USB streaming, source = IT 1
        9, CS_INTERFACE, AC_OUTPUT_TERMINAL, 0x02, 0x01, 0x01, 0x00, 0x01, 0x00,
    };
    memcpy(d + n, terms, sizeof terms); n += sizeof terms;
    if (s_spk_enabled) {
        uint8_t st[] = {
            // IT 3: USB streaming (スマホからの音声), 1 ch
            12, CS_INTERFACE, AC_INPUT_TERMINAL, 0x03, 0x01, 0x01, 0x00, 1, 0x00, 0x00, 0x00, 0x00,
            // OT 4: speaker (= リグの MIC 端子へ), source = IT 3
            9, CS_INTERFACE, AC_OUTPUT_TERMINAL, 0x04, 0x01, 0x03, 0x00, 0x03, 0x00,
        };
        memcpy(d + n, st, sizeof st); n += sizeof st;
    }
    n += put_as(d + n, s_itf_as, 0x02, s_ep_in, 0x05, s_ep_desc);               // mic: iso IN async
    if (s_spk_enabled) n += put_as(d + n, s_itf_spk, 0x03, s_ep_out, 0x09, s_ep_out_desc);   // speaker: iso OUT adaptive
    *itf += nitf;
    memcpy(dst, d, n);
    return n;
}

void uac_mic_register(void) {
    tinyusb_enable_interface(USB_INTERFACE_CUSTOM, s_spk_enabled ? DESC_LEN_SPK : DESC_LEN_MIC, uac_load_descriptor);
}

void uac_spk_enable(bool on) { s_spk_enabled = on; }
bool uac_spk_streaming(void) { return s_spk_streaming; }
uint32_t uac_spk_packets(void) { return s_spk_pkts; }

// スピーカーの音を n 個取り出す (PDM 側の 1 ms ごと)。ずれは rate_adapt で吸収。音がなければ 0 を返して out は無音
static ra_t s_ra_spk;
static bool s_ra_spk_inited = false;
static int16_t spk_pop(void *c) { (void)c; int16_t v = s_spk_rb[s_spk_rd % SPK_RB]; __sync_synchronize(); s_spk_rd++; return v; }
int uac_spk_read(int16_t *out, int n) {
    if (!s_ra_spk_inited) { ra_init(&s_ra_spk, (float)(UAC_SPF * 10)); s_ra_spk_inited = true; }
    uint32_t fill = s_spk_wr - s_spk_rd;
    if (!s_spk_streaming) { s_spk_primed = false; memset(out, 0, (size_t)n * 2); return 0; }
    if (!s_spk_primed) {
        if (fill < (uint32_t)(UAC_SPF * 10)) { memset(out, 0, (size_t)n * 2); return 0; }
        s_spk_primed = true; ra_reset(&s_ra_spk);
    }
    if (ra_run(&s_ra_spk, fill, spk_pop, NULL, out, n) < 0) { s_spk_primed = false; memset(out, 0, (size_t)n * 2); return 0; }
    return n;
}

static void spk_arm(uint8_t rhport) {
    if (!s_spk_streaming || usbd_edpt_busy(rhport, s_ep_out)) return;
    usbd_edpt_xfer(rhport, s_ep_out, (uint8_t *)s_spk_pkt, UAC_EP_SIZE);
}

// ---- class driver ----
static void uacd_init(void) { s_streaming = false; s_alt = 0; }
static bool uacd_deinit(void) { s_streaming = false; return true; }
static void uacd_reset(uint8_t rhport) { (void)rhport; s_streaming = false; s_alt = 0; }

static uint16_t uacd_open(uint8_t rhport, tusb_desc_interface_t const *itf, uint16_t max_len) {
    // only our own AudioControl interface (the MIDI function also starts with an AC interface)
    if (itf->bInterfaceClass != AUD_CLASS || itf->bInterfaceSubClass != AUD_SUB_CONTROL) return 0;
    if (itf->bInterfaceNumber != s_itf_ac) return 0;
    uint8_t const *p = (uint8_t const *)itf;
    uint8_t const *end = p + max_len;
    p = tu_desc_next(p);
    while (p < end) {
        if (tu_desc_type(p) == TUSB_DESC_INTERFACE_ASSOCIATION) break;
        if (tu_desc_type(p) == TUSB_DESC_INTERFACE) {
            uint8_t n = ((tusb_desc_interface_t const *)p)->bInterfaceNumber;
            if (n != s_itf_as && !(s_spk_enabled && n == s_itf_spk)) break;
        }
        p = tu_desc_next(p);
    }
    s_rhport = rhport;
    TU_VERIFY(usbd_edpt_iso_alloc(rhport, s_ep_in, UAC_EP_SIZE), 0);
    TU_VERIFY(usbd_edpt_iso_activate(rhport, (tusb_desc_endpoint_t const *)s_ep_desc), 0);   // 1 回だけ
    if (s_spk_enabled) {
        TU_VERIFY(usbd_edpt_iso_alloc(rhport, s_ep_out, UAC_EP_SIZE), 0);
        TU_VERIFY(usbd_edpt_iso_activate(rhport, (tusb_desc_endpoint_t const *)s_ep_out_desc), 0);
    }
    s_streaming = false;
    s_alt = 0;
    s_spk_streaming = false;
    s_spk_alt = 0;
    return (uint16_t)(p - (uint8_t const *)itf);
}

static bool uacd_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *req) {
    uint8_t type = req->bmRequestType_bit.type;
    uint8_t rcpt = req->bmRequestType_bit.recipient;

    // standard requests to our interfaces: SET/GET_INTERFACE
    if (type == TUSB_REQ_TYPE_STANDARD && rcpt == TUSB_REQ_RCPT_INTERFACE) {
        if (stage != CONTROL_STAGE_SETUP) return true;
        uint8_t itf = tu_u16_low(req->wIndex);
        if (req->bRequest == TUSB_REQ_GET_INTERFACE) {
            s_ctrl_buf[0] = (itf == s_itf_as) ? s_alt : (s_spk_enabled && itf == s_itf_spk) ? s_spk_alt : 0;
            return tud_control_xfer(rhport, req, s_ctrl_buf, 1);
        }
        if (req->bRequest == TUSB_REQ_SET_INTERFACE) {
            if (itf == s_itf_as) {
                s_setitf++;
                s_alt = (uint8_t)req->wValue;
                if (s_alt == 1) {
                    s_streaming = false;
                    s_rd = s_wr;               // drop old samples
                    s_primed = false;
                    s_streaming = true;
                    send_packet(rhport);       // if a packet is still pending it simply continues the chain
                } else {
                    s_streaming = false;       // stop re-queuing (no activate/close, see above)
                }
            } else if (s_spk_enabled && itf == s_itf_spk) {
                s_spk_alt = (uint8_t)req->wValue;
                if (s_spk_alt == 1) {
                    s_spk_rd = s_spk_wr; s_spk_primed = false;
                    s_spk_streaming = true;
                    spk_arm(rhport);
                } else {
                    s_spk_streaming = false;
                }
            }
            return tud_control_status(rhport, req);
        }
        return false;
    }

    // class requests to the endpoint: sampling frequency
    if (type == TUSB_REQ_TYPE_CLASS && rcpt == TUSB_REQ_RCPT_ENDPOINT) {
        uint8_t ctrl = tu_u16_high(req->wValue);
        if (ctrl != EP_CTRL_SAMPLING) return false;
        if (req->bRequest == REQ_SET_CUR) {
            if (stage == CONTROL_STAGE_SETUP) return tud_control_xfer(rhport, req, s_ctrl_buf, 3);
            if (stage == CONTROL_STAGE_DATA) {
                s_cur_rate = (uint32_t)s_ctrl_buf[0] | ((uint32_t)s_ctrl_buf[1] << 8) | ((uint32_t)s_ctrl_buf[2] << 16);
            }
            return true;   // only one rate exists, the value is accepted and ignored
        }
        if (req->bRequest == REQ_GET_CUR || req->bRequest == REQ_GET_MIN ||
            req->bRequest == REQ_GET_MAX || req->bRequest == REQ_GET_RES) {
            if (stage != CONTROL_STAGE_SETUP) return true;
            uint32_t v = (req->bRequest == REQ_GET_RES) ? 0 : UAC_RATE;
            s_ctrl_buf[0] = (uint8_t)v; s_ctrl_buf[1] = (uint8_t)(v >> 8); s_ctrl_buf[2] = (uint8_t)(v >> 16);
            return tud_control_xfer(rhport, req, s_ctrl_buf, 3);
        }
        return false;
    }
    return false;   // no feature unit: everything else is stalled
}

static bool uacd_xfer_cb(uint8_t rhport, uint8_t ep_addr, xfer_result_t result, uint32_t xferred_bytes) {
    (void)result;
    if (ep_addr == s_ep_in && s_streaming) send_packet(rhport);
    if (s_spk_enabled && ep_addr == s_ep_out) {
        // スマホからの音声 1 ms 分 → リングバッファへ (溢れたら古いものから捨てる)
        int n = (int)(xferred_bytes / 2);
        if (n > UAC_SPF + 1) n = UAC_SPF + 1;
        for (int i = 0; i < n; i++) {
            if (s_spk_wr - s_spk_rd >= SPK_RB - 1) s_spk_rd++;
            s_spk_rb[s_spk_wr % SPK_RB] = s_spk_pkt[i];
            __sync_synchronize();
            s_spk_wr++;
        }
        s_spk_pkts++;
        spk_arm(rhport);
    }
    return true;
}

static const usbd_class_driver_t s_uac_driver = {
#if CFG_TUSB_DEBUG >= 2
    .name = "UAC1-MIC-SPK",
#endif
    .init = uacd_init,
    .deinit = uacd_deinit,
    .reset = uacd_reset,
    .open = uacd_open,
    .control_xfer_cb = uacd_control_xfer_cb,
    .xfer_cb = uacd_xfer_cb,
    .sof = NULL,
};

// TinyUSB asks the application for extra class drivers (weak in usbd.c)
usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *driver_count) {
    *driver_count = 1;
    return &s_uac_driver;
}

#endif
