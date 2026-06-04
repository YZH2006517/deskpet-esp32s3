#include "volc_asr.h"
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_websocket_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "miniz.h"
#include "xl9555.h"
#include "myi2s.h"

static const char *TAG = "volc_asr";

#define ASR_URI "wss://openspeech.bytedance.com/api/v3/sauc/bigmodel"
#define ASR_RES "volc.bigasr.sauc.duration"

#define FULL_CLIENT 1
#define AUDIO_ONLY  2
#define FULL_SERVER 9
#define SERVER_ERR  15
#define POS_SEQ     0x01
#define NEG_WSEQ    0x03

#define BIT_DONE BIT0
#define BIT_FAIL BIT1

#define REC_SECONDS 4

typedef struct {
    esp_websocket_client_handle_t client;
    EventGroupHandle_t eg;
    const uint8_t *pcm;
    size_t pcm_len;
    int sr;
    bool audio_sent;
    int seq;
    uint8_t *msg; int msg_len; int msg_got;
    char result[256];
} asr_ctx_t;

static asr_ctx_t g;

static void put_u32(uint8_t *p, uint32_t v) { p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3]; }

/* ---------- gzip (用 ROM miniz: 原始deflate + 手工gzip封装) ---------- */
static __attribute__((unused)) uint8_t *gz_compress(const uint8_t *src, size_t slen, size_t *olen) {
    size_t dlen = 0;
    void *def = tdefl_compress_mem_to_heap(src, slen, &dlen, 128 /*default probes, raw deflate*/);
    if (!def) return NULL;
    uint8_t *out = malloc(10 + dlen + 8);
    if (!out) { free(def); return NULL; }
    static const uint8_t hdr[10] = {0x1f,0x8b,0x08,0,0,0,0,0,0,0xff};
    memcpy(out, hdr, 10);
    memcpy(out + 10, def, dlen);
    free(def);
    uint32_t crc = mz_crc32(MZ_CRC32_INIT, src, slen);
    uint8_t *f = out + 10 + dlen;
    f[0]=crc; f[1]=crc>>8; f[2]=crc>>16; f[3]=crc>>24;
    uint32_t isz = slen;
    f[4]=isz; f[5]=isz>>8; f[6]=isz>>16; f[7]=isz>>24;
    *olen = 10 + dlen + 8;
    return out;
}
static uint8_t *gz_decompress(const uint8_t *src, size_t slen, size_t *olen) {
    if (slen < 18) return NULL;
    return (uint8_t *)tinfl_decompress_mem_to_heap(src + 10, slen - 18, olen, 0);
}

/* ---------- 发帧：header(4)+seq(4)+size(4)+payload（不压缩, compression=0） ---------- */
static void asr_send(uint8_t msg_type, uint8_t flags, int32_t seq, const uint8_t *payload, size_t plen) {
    size_t total = 4 + 4 + 4 + plen;
    uint8_t *f = malloc(total);
    if (!f) return;
    size_t o = 0;
    f[o++]=0x11; f[o++]=(msg_type<<4)|flags; f[o++]=0x10; f[o++]=0x00;  /* 0x10 = JSON, 无压缩 */
    put_u32(f+o, (uint32_t)seq); o+=4;
    put_u32(f+o, plen); o+=4;
    memcpy(f+o, payload, plen); o+=plen;
    esp_websocket_client_send_bin(g.client, (const char *)f, total, pdMS_TO_TICKS(3000));
    free(f);
}

static char *json_config(void) {
    cJSON *r = cJSON_CreateObject();
    cJSON *au = cJSON_AddObjectToObject(r, "audio");
    cJSON_AddStringToObject(au, "format", "pcm");
    cJSON_AddStringToObject(au, "codec", "raw");
    cJSON_AddNumberToObject(au, "sample_rate", g.sr);
    cJSON_AddNumberToObject(au, "channel", 1);
    cJSON *rq = cJSON_AddObjectToObject(r, "request");
    cJSON_AddStringToObject(rq, "model_name", "bigmodel");
    cJSON_AddBoolToObject(rq, "enable_punc", 1);
    cJSON_AddBoolToObject(rq, "enable_itn", 1);
    char *s = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    return s;
}

static void send_all_audio(void) {
    size_t chunk = (size_t)(g.sr * 2) / 5;   /* 200ms */
    size_t off = 0;
    while (off < g.pcm_len) {
        size_t end = off + chunk; if (end > g.pcm_len) end = g.pcm_len;
        bool last = (end >= g.pcm_len);
        g.seq++;
        asr_send(AUDIO_ONLY, last ? NEG_WSEQ : POS_SEQ, last ? -g.seq : g.seq,
                 g.pcm + off, end - off);
        off = end;
    }
    ESP_LOGI(TAG, "音频已全部上传(%d 字节)", (int)g.pcm_len);
}

static void parse_result(const uint8_t *payload, int plen, int compression) {
    const uint8_t *json = payload; size_t jlen = plen; uint8_t *dec = NULL;
    if (compression == 1) { size_t ol = 0; dec = gz_decompress(payload, plen, &ol); if (!dec) return; json = dec; jlen = ol; }
    cJSON *root = cJSON_ParseWithLength((const char *)json, jlen);
    if (root) {
        cJSON *res = cJSON_GetObjectItem(root, "result");
        cJSON *txt = res ? cJSON_GetObjectItem(res, "text") : NULL;
        if (cJSON_IsString(txt) && txt->valuestring && txt->valuestring[0]) {
            strncpy(g.result, txt->valuestring, sizeof(g.result) - 1);
            g.result[sizeof(g.result) - 1] = 0;
        }
        cJSON_Delete(root);
    }
    if (dec) free(dec);
}

static void handle_message(const uint8_t *m, int n) {
    if (n < 4) return;
    int hs = m[0] & 0x0f;
    int msg_type = m[1] >> 4;
    int flags = m[1] & 0x0f;
    int comp = m[2] & 0x0f;
    int ptr = hs * 4;
    bool last = false;
    if (flags & 0x01) ptr += 4;        /* sequence */
    if (flags & 0x02) last = true;

    if (msg_type == FULL_SERVER) {
        if (ptr + 4 <= n) { ptr += 4;  /* payload_size */
            if (ptr <= n) parse_result(m + ptr, n - ptr, comp);
        }
    } else if (msg_type == SERVER_ERR) {
        ESP_LOGE(TAG, "服务器错误");
        xEventGroupSetBits(g.eg, BIT_FAIL);
        return;
    }

    if (!g.audio_sent) { g.audio_sent = true; send_all_audio(); }
    if (last) { xEventGroupSetBits(g.eg, BIT_DONE); }
}

static void ws_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    esp_websocket_event_data_t *d = (esp_websocket_event_data_t *)data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED: {
        ESP_LOGI(TAG, "WSS 已连接，发送配置");
        char *s = json_config();
        g.seq = 1;
        asr_send(FULL_CLIENT, POS_SEQ, 1, (const uint8_t *)s, strlen(s));
        free(s);
        break;
    }
    case WEBSOCKET_EVENT_DATA:
        if (d->op_code == 0x02 || d->op_code == 0x00) {
            if (d->payload_offset == 0) {
                free(g.msg);
                g.msg_len = d->payload_len > 0 ? d->payload_len : d->data_len;
                g.msg = malloc(g.msg_len); g.msg_got = 0;
            }
            if (g.msg && d->payload_offset + d->data_len <= g.msg_len) {
                memcpy(g.msg + d->payload_offset, d->data_ptr, d->data_len);
                g.msg_got += d->data_len;
                if (g.msg_got >= g.msg_len) { handle_message(g.msg, g.msg_len); free(g.msg); g.msg = NULL; }
            }
        }
        break;
    case WEBSOCKET_EVENT_ERROR:
        ESP_LOGE(TAG, "WSS 错误");
        xEventGroupSetBits(g.eg, BIT_FAIL);
        break;
    default: break;
    }
}

/* 录音 REC_SECONDS 秒：关喇叭，麦克风(立体声取左)→单声道 PCM(PSRAM) */
static uint8_t *record_audio(int sr, size_t *out_len) {
    size_t bytes = (size_t)sr * 2 * REC_SECONDS;
    uint8_t *buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    if (!buf) return NULL;
    xl9555_pin_write(SPK_EN_IO, 1);   /* 录音时关喇叭 */
    static int16_t stereo[512];
    size_t off = 0;
    while (off < bytes) {
        size_t nb = i2s_rx_read((uint8_t *)stereo, sizeof(stereo));
        int frames = nb / 4;
        for (int i = 0; i < frames && off + 2 <= bytes; i++) {
            *(int16_t *)(buf + off) = stereo[2 * i];
            off += 2;
        }
    }
    *out_len = bytes;
    return buf;
}

/* 用已收好的 PCM(16k 单声道) 做识别，不自己录音(pcm 由调用方持有/释放) */
int volc_asr_recognize_pcm(char *out_text, size_t out_size,
                           const char *app_key, const char *access_key, int sample_rate,
                           const uint8_t *pcm, size_t pcm_len) {
    memset(&g, 0, sizeof(g));
    g.sr = sample_rate;
    g.pcm = pcm;
    g.pcm_len = pcm_len;

    g.eg = xEventGroupCreate();
    char hdrs[300];
    snprintf(hdrs, sizeof(hdrs),
             "X-Api-Resource-Id: %s\r\nX-Api-Access-Key: %s\r\nX-Api-App-Key: %s\r\nX-Api-Request-Id: deskpet-%lu\r\n",
             ASR_RES, access_key, app_key, (unsigned long)xTaskGetTickCount());
    esp_websocket_client_config_t cfg = {
        .uri = ASR_URI,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .headers = hdrs,
        .buffer_size = 8192,
        .disable_auto_reconnect = true,
        .task_stack = 6144,
        .network_timeout_ms = 10000,
    };
    g.client = esp_websocket_client_init(&cfg);
    if (!g.client) { vEventGroupDelete(g.eg); return -2; }
    esp_websocket_register_events(g.client, WEBSOCKET_EVENT_ANY, ws_handler, NULL);
    esp_websocket_client_start(g.client);

    EventBits_t b = xEventGroupWaitBits(g.eg, BIT_DONE | BIT_FAIL, pdTRUE, pdFALSE, pdMS_TO_TICKS(20000));

    esp_websocket_client_close(g.client, pdMS_TO_TICKS(1000));
    esp_websocket_client_destroy(g.client);
    free(g.msg); g.msg = NULL;
    g.pcm = NULL;
    vEventGroupDelete(g.eg);

    if (b & BIT_DONE) {
        strncpy(out_text, g.result, out_size - 1);
        out_text[out_size - 1] = 0;
        return 0;
    }
    return -3;
}

/* 兼容：自己录固定时长再识别(现已改用 VAD 动态收音, 此函数备用) */
int volc_asr_recognize(char *out_text, size_t out_size,
                       const char *app_key, const char *access_key, int sample_rate) {
    size_t len = 0;
    uint8_t *pcm = record_audio(sample_rate, &len);
    if (!pcm) return -1;
    int r = volc_asr_recognize_pcm(out_text, out_size, app_key, access_key, sample_rate, pcm, len);
    free(pcm);
    return r;
}
