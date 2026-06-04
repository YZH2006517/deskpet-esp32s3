#include "volc_tts.h"
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_websocket_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "myi2s.h"

static const char *TAG = "volc_tts";

#define TTS_URI   "wss://openspeech.bytedance.com/api/v3/tts/bidirection"
#define RES_ID    "volc.service_type.10029"
#define NS        "BidirectionalTTS"

/* events */
#define EV_StartConnection 1
#define EV_FinishSession   102
#define EV_ConnectionStarted 50
#define EV_StartSession    100
#define EV_SessionStarted  150
#define EV_SessionFinished 152
#define EV_SessionFailed   153
#define EV_TaskRequest     200

#define BIT_DONE BIT0
#define BIT_FAIL BIT1

typedef struct {
    esp_websocket_client_handle_t client;
    EventGroupHandle_t eg;
    char conn_id[24];
    char session_id[64];
    const char *text;
    const char *speaker;
    int sr;
    /* WS 消息重组缓冲 */
    uint8_t *msg;
    int msg_len;
    int msg_got;
} tts_ctx_t;

static tts_ctx_t g;

/* ---------- 字节序 ---------- */
static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* ---------- 组帧并发送：header(4) + event(4) + [idlen(4)+id] + plen(4)+payload ---------- */
static void send_frame(int32_t event, const char *idstr, const char *payload) {
    size_t plen = strlen(payload);
    size_t idlen = idstr ? strlen(idstr) : 0;
    size_t total = 4 + 4 + (idstr ? 4 + idlen : 0) + 4 + plen;
    uint8_t *f = malloc(total);
    if (!f) return;
    size_t o = 0;
    f[o++] = 0x11; f[o++] = 0x14; f[o++] = 0x10; f[o++] = 0x00; /* FullClient+Event, JSON, no-gzip */
    put_u32(f + o, (uint32_t)event); o += 4;
    if (idstr) { put_u32(f + o, idlen); o += 4; memcpy(f + o, idstr, idlen); o += idlen; }
    put_u32(f + o, plen); o += 4; memcpy(f + o, payload, plen); o += plen;
    esp_websocket_client_send_bin(g.client, (const char *)f, total, pdMS_TO_TICKS(3000));
    free(f);
}

/* ---------- 构造 JSON ---------- */
static char *json_session(void) {
    cJSON *r = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "event", EV_StartSession);
    cJSON_AddStringToObject(r, "namespace", NS);
    cJSON *rp = cJSON_AddObjectToObject(r, "req_params");
    cJSON_AddStringToObject(rp, "speaker", g.speaker);
    cJSON *ap = cJSON_AddObjectToObject(rp, "audio_params");
    cJSON_AddStringToObject(ap, "format", "pcm");
    cJSON_AddNumberToObject(ap, "sample_rate", g.sr);
    char *s = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    return s;
}
static char *json_task(void) {
    cJSON *r = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "event", EV_TaskRequest);
    cJSON_AddStringToObject(r, "namespace", NS);
    cJSON *rp = cJSON_AddObjectToObject(r, "req_params");
    cJSON_AddStringToObject(rp, "text", g.text);
    cJSON_AddStringToObject(rp, "speaker", g.speaker);
    cJSON *ap = cJSON_AddObjectToObject(rp, "audio_params");
    cJSON_AddStringToObject(ap, "format", "pcm");
    cJSON_AddNumberToObject(ap, "sample_rate", g.sr);
    char *s = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    return s;
}

/* ---------- 播放：单声道 PCM 扩成立体声喂 I2S ---------- */
static void play_pcm(const uint8_t *audio, int len) {
    static int16_t st[1024];
    const int16_t *mono = (const int16_t *)audio;
    int samples = len / 2;
    int i = 0;
    while (i < samples) {
        int chunk = (samples - i) < 512 ? (samples - i) : 512;
        for (int j = 0; j < chunk; j++) { st[2 * j] = mono[i + j]; st[2 * j + 1] = mono[i + j]; }
        i2s_tx_write((uint8_t *)st, chunk * 4);
        i += chunk;
    }
}

/* ---------- 解析一条完整消息并驱动状态机 ---------- */
static void handle_message(const uint8_t *m, int n) {
    if (n < 4) return;
    int hs = m[0] & 0x0f;
    int flags = m[1] & 0x0f;
    int ser = m[2] >> 4;
    int ptr = hs * 4;
    int32_t event = -1;
    const uint8_t *audio = NULL;
    int audio_len = 0;

    if (flags == 0x04 && ptr + 4 <= n) {        /* CONTAIN_EVENT */
        event = (int32_t)be32(m + ptr); ptr += 4;
        if (event != 1 && event != 2 && event != 50 && event != 51 && event != 52) {
            if (ptr + 4 <= n) { uint32_t l = be32(m + ptr); ptr += 4;
                int c = l < sizeof(g.session_id) - 1 ? l : sizeof(g.session_id) - 1;
                if (ptr + (int)l <= n) { memcpy(g.session_id, m + ptr, c); g.session_id[c] = 0; }
                ptr += l; }
        }
        if (event == 50 || event == 51 || event == 52) {
            if (ptr + 4 <= n) { uint32_t l = be32(m + ptr); ptr += 4 + l; }
        }
    }
    if (ptr + 4 <= n) ptr += 4;                 /* 跳过 payload_size */
    const uint8_t *payload = m + ptr;
    int payload_len = (ptr <= n) ? (n - ptr) : 0;
    if (ser == 0) { audio = payload; audio_len = payload_len; }  /* NO_SERIALIZATION = 音频 */
    int plog = payload_len > 240 ? 240 : payload_len;            /* 日志最多打 240 字节 */

    if (event == EV_ConnectionStarted) {
        ESP_LOGI(TAG, "连接已建立，开始会话");
        char *s = json_session(); send_frame(EV_StartSession, g.conn_id, s); free(s);
    } else if (event == EV_SessionStarted) {
        ESP_LOGI(TAG, "会话已建立(session=%s)，发送文本", g.session_id);
        char *s = json_task(); send_frame(EV_TaskRequest, g.session_id, s); free(s);
        send_frame(EV_FinishSession, g.session_id, "{}");
    } else if (audio_len > 0) {
        play_pcm(audio, audio_len);
    } else if (event == EV_SessionFinished) {
        ESP_LOGI(TAG, "播放完成");
        xEventGroupSetBits(g.eg, BIT_DONE);
    } else if (event == EV_SessionFailed || event == 51) {
        ESP_LOGE(TAG, "会话失败 event=%d: %.*s", (int)event, plog, (const char *)payload);
        xEventGroupSetBits(g.eg, BIT_FAIL);
    } else if (event >= 0 && ser != 0 && plog > 0) {
        /* 其他事件(可能含服务器错误说明)，打出来便于排查 */
        ESP_LOGW(TAG, "event=%d ser=%d 负载: %.*s", (int)event, ser, plog, (const char *)payload);
    }
}

static void ws_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    esp_websocket_event_data_t *d = (esp_websocket_event_data_t *)data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "WSS 已连接，发送 StartConnection");
        send_frame(EV_StartConnection, NULL, "{}");
        break;
    case WEBSOCKET_EVENT_DATA:
        if (d->op_code == 0x02 || d->op_code == 0x00) {   /* 二进制(可能分片) */
            if (d->payload_offset == 0) {
                free(g.msg);
                g.msg = malloc(d->payload_len > 0 ? d->payload_len : d->data_len);
                g.msg_len = d->payload_len > 0 ? d->payload_len : d->data_len;
                g.msg_got = 0;
            }
            if (g.msg && d->payload_offset + d->data_len <= g.msg_len) {
                memcpy(g.msg + d->payload_offset, d->data_ptr, d->data_len);
                g.msg_got += d->data_len;
                if (g.msg_got >= g.msg_len) {
                    handle_message(g.msg, g.msg_len);
                    free(g.msg); g.msg = NULL;
                }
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

int volc_tts_say(const char *text, const char *app_key, const char *access_key,
                 const char *speaker, int sample_rate, const char *resource_id) {
    memset(&g, 0, sizeof(g));
    g.text = text; g.speaker = speaker; g.sr = sample_rate;
    const char *res = (resource_id && resource_id[0]) ? resource_id : RES_ID;
    snprintf(g.conn_id, sizeof(g.conn_id), "deskpet-%lu", (unsigned long)xTaskGetTickCount());
    g.eg = xEventGroupCreate();

    char headers[320];
    snprintf(headers, sizeof(headers),
             "X-Api-App-Key: %s\r\nX-Api-Access-Key: %s\r\nX-Api-Resource-Id: %s\r\nX-Api-Connect-Id: %s\r\n",
             app_key, access_key, res, g.conn_id);

    esp_websocket_client_config_t cfg = {
        .uri = TTS_URI,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .headers = headers,
        .buffer_size = 8192,
        .disable_auto_reconnect = true,
        .task_stack = 6144,
        .network_timeout_ms = 10000,
    };
    g.client = esp_websocket_client_init(&cfg);
    if (!g.client) { vEventGroupDelete(g.eg); return -1; }
    esp_websocket_register_events(g.client, WEBSOCKET_EVENT_ANY, ws_handler, NULL);
    esp_websocket_client_start(g.client);

    EventBits_t b = xEventGroupWaitBits(g.eg, BIT_DONE | BIT_FAIL, pdTRUE, pdFALSE, pdMS_TO_TICKS(20000));

    esp_websocket_client_close(g.client, pdMS_TO_TICKS(1000));
    esp_websocket_client_destroy(g.client);
    free(g.msg); g.msg = NULL;
    vEventGroupDelete(g.eg);

    if (b & BIT_DONE) return 0;
    ESP_LOGE(TAG, "TTS 失败/超时 (bits=0x%x)", (int)b);
    return -2;
}
