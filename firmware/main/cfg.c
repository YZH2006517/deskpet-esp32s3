#include "cfg.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "cJSON.h"
#include "spi_sd.h"

static const char *TAG = "cfg";
#define CFG_PATH "/0:/deskpet.json"

/* 把 JSON 字符串字段拷进 dst（缺省则保留 dst 原值=默认） */
static void get_str(const cJSON *root, const char *key, char *dst, size_t n) {
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsString(it) && it->valuestring) {
        strncpy(dst, it->valuestring, n - 1);
        dst[n - 1] = '\0';
    }
}

static int get_int(const cJSON *root, const char *key, int def) {
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsNumber(it) ? it->valueint : def;
}
static bool get_bool(const cJSON *root, const char *key, bool def) {
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it);
    return def;
}

static void set_defaults(deskpet_cfg_t *c) {
    memset(c, 0, sizeof(*c));
    strcpy(c->llm_endpoint, "ep-20260520020123-t24jc");
    strcpy(c->pet_name, "豆豆");
    strcpy(c->speaker, "zh_female_wanwanxiaohe_moon_bigtts");
    strcpy(c->tts_resource, "volc.service_type.10029");
    strcpy(c->wake_word, "nihaoxiaozhi");
    strcpy(c->reply_style, "2~4句、口语化、有想法和小幽默，自然别啰嗦");
    c->mem_rounds = 4;
    strcpy(c->eye_color, "07FF");
    c->sample_rate = 16000;
    c->spk_vol = 24;
    c->mic_gain = 8;
    c->wake_enable = true;
    c->vad_trail_ms = 700;
    c->vad_max_ms = 10000;
    c->vad_giveup_ms = 3000;
    c->eye_size_pct = 28;
    c->eye_blink = true;
    c->eye_idle = true;
}

int cfg_load_from_sd(deskpet_cfg_t *cfg) {
    set_defaults(cfg);

    if (sd_spi_init() != ESP_OK) {
        ESP_LOGE(TAG, "SD 卡挂载失败（检查是否插好、FAT32 格式）");
        return -1;
    }
    ESP_LOGI(TAG, "SD 卡已挂载到 /0:");

    FILE *f = fopen(CFG_PATH, "r");
    if (!f) {
        ESP_LOGE(TAG, "打不开 %s（请把 deskpet.json 放到 SD 根目录）", CFG_PATH);
        return -2;
    }
    char *buf = malloc(4096);     /* 放堆上，避免 main_task 栈溢出踩坏内存 */
    if (!buf) { fclose(f); return -5; }
    size_t len = fread(buf, 1, 4095, f);
    fclose(f);
    buf[len] = '\0';

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        ESP_LOGE(TAG, "deskpet.json 解析失败（JSON 格式错误）");
        return -3;
    }
    get_str(root, "wifi_ssid", cfg->wifi_ssid, sizeof(cfg->wifi_ssid));
    get_str(root, "wifi_pass", cfg->wifi_pass, sizeof(cfg->wifi_pass));
    get_str(root, "ark_key", cfg->ark_key, sizeof(cfg->ark_key));
    get_str(root, "llm_endpoint", cfg->llm_endpoint, sizeof(cfg->llm_endpoint));
    get_str(root, "volc_app", cfg->volc_app, sizeof(cfg->volc_app));
    get_str(root, "volc_token", cfg->volc_token, sizeof(cfg->volc_token));
    get_str(root, "pc_agent", cfg->pc_agent, sizeof(cfg->pc_agent));
    get_str(root, "pet_name", cfg->pet_name, sizeof(cfg->pet_name));
    get_str(root, "speaker", cfg->speaker, sizeof(cfg->speaker));
    get_str(root, "tts_resource", cfg->tts_resource, sizeof(cfg->tts_resource));
    get_str(root, "wake_word", cfg->wake_word, sizeof(cfg->wake_word));
    get_str(root, "persona", cfg->persona, sizeof(cfg->persona));
    get_str(root, "reply_style", cfg->reply_style, sizeof(cfg->reply_style));
    get_str(root, "eye_color", cfg->eye_color, sizeof(cfg->eye_color));
    cfg->mem_rounds    = get_int(root, "mem_rounds", cfg->mem_rounds);
    cfg->sample_rate   = get_int(root, "sample_rate", cfg->sample_rate);
    cfg->spk_vol       = get_int(root, "spk_vol", cfg->spk_vol);
    cfg->mic_gain      = get_int(root, "mic_gain", cfg->mic_gain);
    cfg->vad_trail_ms  = get_int(root, "vad_trail_ms", cfg->vad_trail_ms);
    cfg->vad_max_ms    = get_int(root, "vad_max_ms", cfg->vad_max_ms);
    cfg->vad_giveup_ms = get_int(root, "vad_giveup_ms", cfg->vad_giveup_ms);
    cfg->eye_size_pct  = get_int(root, "eye_size_pct", cfg->eye_size_pct);
    cfg->wake_enable   = get_bool(root, "wake_enable", cfg->wake_enable);
    cfg->eye_blink     = get_bool(root, "eye_blink", cfg->eye_blink);
    cfg->eye_idle      = get_bool(root, "eye_idle", cfg->eye_idle);
    cJSON_Delete(root);

    if (cfg->wifi_ssid[0] == '\0') {
        ESP_LOGE(TAG, "配置缺少 wifi_ssid");
        return -4;
    }
    return 0;
}

int cfg_save_to_sd(const deskpet_cfg_t *cfg) {
    cJSON *r = cJSON_CreateObject();
    if (!r) return -1;
    cJSON_AddStringToObject(r, "wifi_ssid", cfg->wifi_ssid);
    cJSON_AddStringToObject(r, "wifi_pass", cfg->wifi_pass);
    cJSON_AddStringToObject(r, "ark_key", cfg->ark_key);
    cJSON_AddStringToObject(r, "llm_endpoint", cfg->llm_endpoint);
    cJSON_AddStringToObject(r, "volc_app", cfg->volc_app);
    cJSON_AddStringToObject(r, "volc_token", cfg->volc_token);
    cJSON_AddStringToObject(r, "pc_agent", cfg->pc_agent);
    cJSON_AddStringToObject(r, "pet_name", cfg->pet_name);
    cJSON_AddStringToObject(r, "speaker", cfg->speaker);
    cJSON_AddStringToObject(r, "tts_resource", cfg->tts_resource);
    cJSON_AddStringToObject(r, "persona", cfg->persona);
    cJSON_AddStringToObject(r, "reply_style", cfg->reply_style);
    cJSON_AddNumberToObject(r, "mem_rounds", cfg->mem_rounds);
    cJSON_AddNumberToObject(r, "sample_rate", cfg->sample_rate);
    cJSON_AddNumberToObject(r, "spk_vol", cfg->spk_vol);
    cJSON_AddNumberToObject(r, "mic_gain", cfg->mic_gain);
    cJSON_AddBoolToObject(r, "wake_enable", cfg->wake_enable);
    cJSON_AddStringToObject(r, "wake_word", cfg->wake_word);
    cJSON_AddNumberToObject(r, "vad_trail_ms", cfg->vad_trail_ms);
    cJSON_AddNumberToObject(r, "vad_max_ms", cfg->vad_max_ms);
    cJSON_AddNumberToObject(r, "vad_giveup_ms", cfg->vad_giveup_ms);
    cJSON_AddStringToObject(r, "eye_color", cfg->eye_color);
    cJSON_AddNumberToObject(r, "eye_size_pct", cfg->eye_size_pct);
    cJSON_AddBoolToObject(r, "eye_blink", cfg->eye_blink);
    cJSON_AddBoolToObject(r, "eye_idle", cfg->eye_idle);

    char *txt = cJSON_Print(r);
    cJSON_Delete(r);
    if (!txt) return -2;

    FILE *f = fopen(CFG_PATH, "w");
    if (!f) { ESP_LOGE(TAG, "写 %s 失败", CFG_PATH); free(txt); return -3; }
    fputs(txt, f);
    fclose(f);
    free(txt);
    ESP_LOGI(TAG, "配置已写回 SD");
    return 0;
}
