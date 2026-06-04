#include "doubao.h"
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "mem.h"

static const char *TAG = "doubao";
#define ARK_URL "https://ark.cn-beijing.volces.com/api/v3/chat/completions"
#define DEFAULT_PERSONA "你是一只名叫豆豆的桌面电子宠物，性格活泼机灵、有点小调皮，像个会接梗、懂主人的贴心小伙伴。"

/* 累积 HTTP 响应 */
typedef struct { char *buf; int len; int cap; } resp_t;
static resp_t g_resp;

static esp_err_t http_evt(esp_http_client_event_t *e) {
    if (e->event_id == HTTP_EVENT_ON_DATA) {
        if (g_resp.len + e->data_len < g_resp.cap) {
            memcpy(g_resp.buf + g_resp.len, e->data, e->data_len);
            g_resp.len += e->data_len;
            g_resp.buf[g_resp.len] = 0;
        }
    }
    return ESP_OK;
}

int doubao_chat(const char *user_text, const char *persona, const char *reply_style,
                const char *ark_key, const char *endpoint, char *out, size_t out_size) {
    /* 请求体 */
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "model", endpoint);
    cJSON *msgs = cJSON_AddArrayToObject(root, "messages");
    cJSON *sys = cJSON_CreateObject();
    cJSON_AddStringToObject(sys, "role", "system");
    char sysbuf[1536];
    const char *rs = (reply_style && reply_style[0]) ? reply_style : "2~4句、口语化、自然";
    snprintf(sysbuf, sizeof(sysbuf), "%s 用中文回答，%s。"
             "在每次回复的最开头加一个情绪标签，只能是 [happy] [sad] [angry] [surprise] [think] [love] [cry] [neutral] 其中之一，"
             "标签后紧跟你要说的话；标签要符合这句话的情绪，不要解释这个标签。"
             "如果主人要你定提醒或闹钟，在回复末尾另起一行加标签：[remind|秒数|提醒内容] 表示多少秒后提醒(如5分钟写300)；"
             "或 [remind|HH:MM|提醒内容] 表示每天到点提醒。普通聊天不要加 remind 标签。",
             (persona && persona[0]) ? persona : DEFAULT_PERSONA, rs);
    cJSON_AddStringToObject(sys, "content", sysbuf);
    cJSON_AddItemToArray(msgs, sys);
    /* 插入多轮历史(SD 持久化) */
    cJSON *hist = mem_array();
    if (hist) {
        int hn = cJSON_GetArraySize(hist);
        for (int i = 0; i < hn; i++)
            cJSON_AddItemToArray(msgs, cJSON_Duplicate(cJSON_GetArrayItem(hist, i), 1));
    }
    cJSON *um = cJSON_CreateObject();
    cJSON_AddStringToObject(um, "role", "user");
    cJSON_AddStringToObject(um, "content", user_text);
    cJSON_AddItemToArray(msgs, um);
    cJSON_AddBoolToObject(root, "stream", 0);
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return -1;

    /* 响应缓冲(堆) */
    g_resp.cap = 8192;
    g_resp.buf = malloc(g_resp.cap);
    g_resp.len = 0;
    if (!g_resp.buf) { free(body); return -2; }
    g_resp.buf[0] = 0;

    char auth[160];
    snprintf(auth, sizeof(auth), "Bearer %s", ark_key);

    esp_http_client_config_t cfg = {
        .url = ARK_URL,
        .method = HTTP_METHOD_POST,
        .event_handler = http_evt,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    esp_http_client_set_header(c, "Content-Type", "application/json");
    esp_http_client_set_header(c, "Authorization", auth);
    esp_http_client_set_post_field(c, body, strlen(body));

    int ret = -3;
    esp_err_t err = esp_http_client_perform(c);
    int status = esp_http_client_get_status_code(c);
    if (err == ESP_OK && status == 200) {
        cJSON *r = cJSON_Parse(g_resp.buf);
        if (r) {
            cJSON *choices = cJSON_GetObjectItem(r, "choices");
            cJSON *c0 = choices ? cJSON_GetArrayItem(choices, 0) : NULL;
            cJSON *msg = c0 ? cJSON_GetObjectItem(c0, "message") : NULL;
            cJSON *content = msg ? cJSON_GetObjectItem(msg, "content") : NULL;
            if (cJSON_IsString(content) && content->valuestring) {
                strncpy(out, content->valuestring, out_size - 1);
                out[out_size - 1] = 0;
                ret = 0;
            }
            cJSON_Delete(r);
        }
        if (ret != 0) ESP_LOGE(TAG, "解析回复失败: %.120s", g_resp.buf);
    } else {
        ESP_LOGE(TAG, "HTTP 失败 err=%d status=%d resp=%.120s", err, status, g_resp.buf);
    }

    esp_http_client_cleanup(c);
    free(body);
    free(g_resp.buf); g_resp.buf = NULL;
    return ret;
}
