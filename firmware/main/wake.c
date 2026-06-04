#include "wake.h"
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_afe_config.h"
#include "esp_afe_sr_models.h"
#include "model_path.h"
#include "esp_wn_models.h"
#include "myi2s.h"

static const char *TAG = "wake";

static const esp_afe_sr_iface_t *s_afe = NULL;
static esp_afe_sr_data_t *s_data = NULL;
static int s_chunk = 0;        /* feed 每通道样本数 */
static int s_ch = 1;           /* feed 通道数(单麦=1) */
static int16_t *s_stereo = NULL;  /* i2s 立体声读缓冲 */
static int16_t *s_mono = NULL;    /* 喂给 AFE 的单声道缓冲 */
static int s_trail_ms = 700, s_giveup_ms = 3000;
static char s_wake_word[32] = "";   /* 空=用模型分区里的第一个 */

void wake_set_vad(int trail_ms, int giveup_ms) {
    if (trail_ms > 0) s_trail_ms = trail_ms;
    if (giveup_ms > 0) s_giveup_ms = giveup_ms;
}

void wake_set_word(const char *keyword) {
    if (keyword && keyword[0]) { strncpy(s_wake_word, keyword, sizeof(s_wake_word) - 1); s_wake_word[sizeof(s_wake_word) - 1] = 0; }
}

int wake_init(void) {
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models || models->num <= 0) { ESP_LOGE(TAG, "未找到唤醒模型(检查 model 分区/srmodels.bin)"); return -1; }
    /* 按配置的关键词选唤醒模型；没匹配到就退回第一个 */
    char *wn = esp_srmodel_filter(models, ESP_WN_PREFIX, s_wake_word[0] ? s_wake_word : NULL);
    if (!wn) wn = esp_srmodel_filter(models, ESP_WN_PREFIX, NULL);
    ESP_LOGI(TAG, "唤醒模型: %s (请求关键词=%s)", wn ? wn : "(无)", s_wake_word[0] ? s_wake_word : "默认");

    afe_config_t *cfg = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!cfg) return -2;
    cfg->aec_init = false;     /* 单麦无参考，不用回声消除 */
    cfg->vad_init = true;      /* 开 VAD，用于动态收音断句 */
    if (wn) cfg->wakenet_model_name = wn;  /* 指定用哪个唤醒词 */
    cfg->wakenet_model_name_2 = NULL;      /* 只加载1个模型,省内存(否则TLS握手OOM) */

    s_afe = esp_afe_handle_from_config(cfg);
    if (!s_afe) { afe_config_free(cfg); return -3; }
    s_data = s_afe->create_from_config(cfg);
    afe_config_free(cfg);
    if (!s_data) return -4;

    s_chunk = s_afe->get_feed_chunksize(s_data);
    s_ch = s_afe->get_feed_channel_num(s_data);
    s_stereo = malloc((size_t)s_chunk * 2 * sizeof(int16_t));
    s_mono = malloc((size_t)s_chunk * (s_ch < 1 ? 1 : s_ch) * sizeof(int16_t));
    if (!s_stereo || !s_mono) return -5;
    ESP_LOGI(TAG, "AFE 就绪: feed_chunk=%d ch=%d。说\"你好小智\"唤醒", s_chunk, s_ch);
    return 0;
}

bool wake_listen_step(void) {
    if (!s_data) return false;
    /* 读 s_chunk 个立体声帧(16k)，取左声道→单声道 */
    size_t need = (size_t)s_chunk * 2 * sizeof(int16_t);
    size_t got = 0;
    while (got < need) {
        size_t n = i2s_rx_read(((uint8_t *)s_stereo) + got, need - got);
        if (n == 0) break;
        got += n;
    }
    for (int i = 0; i < s_chunk; i++) s_mono[i] = s_stereo[2 * i];

    s_afe->feed(s_data, s_mono);
    afe_fetch_result_t *r = s_afe->fetch(s_data);
    return (r && r->ret_value != -1 && r->wakeup_state == WAKENET_DETECTED);
}

void wake_reset(void) {
    if (s_afe && s_data) s_afe->reset_buffer(s_data);
}

/* VAD 动态收音：持续喂 AFE 收处理后的音频，说话停顿后自动结束。
 * 返回 0 并给出 PSRAM 缓冲(调用方 free)；非0=失败/没说话 */
int wake_capture(uint8_t **out_pcm, size_t *out_len, int max_ms) {
    if (!s_data || !out_pcm || !out_len) return -1;
    size_t cap = (size_t)16000 * 2 * max_ms / 1000;
    uint8_t *buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!buf) return -2;

    size_t len = 0;
    bool started = false;
    int silence_ms = 0, elapsed_ms = 0, nospeech_ms = 0;
    const int TRAIL_MS = s_trail_ms;     /* 说完停顿这么久就结束 */
    const int GIVEUP_MS = s_giveup_ms;   /* 一直没说话就放弃 */

    while (elapsed_ms < max_ms) {
        size_t need = (size_t)s_chunk * 2 * sizeof(int16_t), got = 0;
        while (got < need) { size_t n = i2s_rx_read(((uint8_t *)s_stereo) + got, need - got); if (!n) break; got += n; }
        for (int i = 0; i < s_chunk; i++) s_mono[i] = s_stereo[2 * i];
        s_afe->feed(s_data, s_mono);
        afe_fetch_result_t *r = s_afe->fetch(s_data);
        if (!r) continue;

        int chunk_ms = (r->data_size > 0) ? (r->data_size / 2 / 16) : (s_chunk / 16);
        elapsed_ms += chunk_ms;
        if (r->data && r->data_size > 0 && len + r->data_size <= cap) {
            memcpy(buf + len, r->data, r->data_size);
            len += r->data_size;
        }
        if (r->vad_state == VAD_SPEECH) { started = true; silence_ms = 0; }
        else if (started) { silence_ms += chunk_ms; if (silence_ms > TRAIL_MS) break; }
        else { nospeech_ms += chunk_ms; if (nospeech_ms > GIVEUP_MS) break; }
    }

    if (!started || len < 3200) { free(buf); return -3; }
    *out_pcm = buf;
    *out_len = len;
    ESP_LOGI(TAG, "收音结束: %d 字节, %d ms", (int)len, elapsed_ms);
    return 0;
}
