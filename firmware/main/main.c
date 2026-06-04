/**
 ******************************************************************************
 * @file        main.c
 * @brief       DeskPet 纯开发板独立固件（板子直连火山云，不需要 PC）
 *
 * 里程碑进度：
 *   [SD1] 配置存 SD 卡(/0:/deskpet.json) 读取 + 连 WiFi   ← 当前
 *   [SD2] 板子直连火山 TTS（待做）
 *   [SD3] 板子直连火山 ASR（待做）
 *   [SD4] 板子直连豆包 LLM（待做）
 *   [SD5] 整合闭环 + 人格 + 情绪（待做）
 ******************************************************************************
 */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "driver/gpio.h"

#include "led.h"
#include "myiic.h"
#include "xl9555.h"
#include "es8388.h"
#include "myi2s.h"
#include "cfg.h"
#include "volc_tts.h"
#include "volc_asr.h"
#include "doubao.h"
#include "face.h"
#include "mem.h"
#include "wake.h"
#include "ui_setup.h"
#include "motion.h"
#include "clock.h"
#include "cjkfont.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

#define BOOT_GPIO GPIO_NUM_0

#define TAG "deskpet"

static deskpet_cfg_t g_cfg;

/* ===================== WiFi ===================== */
#define WIFI_CONNECTED_BIT BIT0
static EventGroupHandle_t s_wifi_eg;

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi 断连，重连...");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "获取 IP: " IPSTR, IP2STR(&e->ip_info.ip));
        xEventGroupSetBits(s_wifi_eg, WIFI_CONNECTED_BIT);
    }
}

static bool wifi_init_sta(const char *ssid, const char *pass) {
    s_wifi_eg = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_config_t wc = {0};
    strncpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid) - 1);
    strncpy((char *)wc.sta.password, pass, sizeof(wc.sta.password) - 1);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);  /* 关省电：避免 modem-sleep PHY PLL deinit 在ISR里崩溃 */

    EventBits_t b = xEventGroupWaitBits(s_wifi_eg, WIFI_CONNECTED_BIT, pdFALSE, pdFALSE, pdMS_TO_TICKS(30000));
    return (b & WIFI_CONNECTED_BIT) != 0;
}

/* ===================== 音频(为 SD2 准备，先初始化好) ===================== */
static void audio_codec_cfg(int sr, int spk_vol, int mic_gain) {
    if (mic_gain < 0) mic_gain = 0;
    if (mic_gain > 8) mic_gain = 8;
    if (spk_vol < 0) spk_vol = 0;
    if (spk_vol > 33) spk_vol = 33;
    es8388_adda_cfg(1, 1);
    es8388_input_cfg(0);
    es8388_mic_gain(mic_gain);
    es8388_output_cfg(1, 1);
    es8388_hpvol_set(spk_vol);
    es8388_spkvol_set(spk_vol);
    es8388_i2s_cfg(0, 3);
    myi2s_init();
    i2s_set_samplerate_bits_sample(sr, I2S_BITS_PER_SAMPLE_16BIT);
    i2s_trx_start();
}

/* 解析回复开头的情绪标签 [happy]/[sad]/[angry]/[surprise]/[think]/[neutral]，
 * 返回对应表情，并把标签从文本里删掉(不让它被读出来) */
static face_t take_emotion(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\n') p++;
    if (*p != '[') return FACE_SPEAK;
    char *close = strchr(p, ']');
    if (!close || (close - p) > 12) return FACE_SPEAK;
    char tag[12] = {0};
    int n = (int)(close - p - 1);
    if (n < 0) n = 0;
    if (n > 11) n = 11;
    memcpy(tag, p + 1, n);
    face_t f = FACE_SPEAK;
    if (!strcmp(tag, "happy")) f = FACE_HAPPY;
    else if (!strcmp(tag, "love")) f = FACE_LOVE;
    else if (!strcmp(tag, "sad")) f = FACE_SAD;
    else if (!strcmp(tag, "cry")) f = FACE_CRY;
    else if (!strcmp(tag, "angry")) f = FACE_ANGRY;
    else if (!strcmp(tag, "surprise")) f = FACE_SURPRISE;
    else if (!strcmp(tag, "think")) f = FACE_THINK;
    char *rest = close + 1;
    while (*rest == ' ' || *rest == '\n') rest++;
    memmove(s, rest, strlen(rest) + 1);
    return f;
}

/* 解析回复里的 [remind|秒数或HH:MM|内容] 标签，排程提醒并从文本删掉 */
static void take_reminder(char *s) {
    char *p = strstr(s, "[remind|");
    if (!p) return;
    char *spec = p + 8;
    char *bar = strchr(spec, '|');
    char *close = strchr(spec, ']');
    if (!bar || !close || bar > close) return;
    char sp[16] = {0}, msg[64] = {0};
    int sl = (int)(bar - spec); if (sl > 15) sl = 15; if (sl < 0) sl = 0;
    memcpy(sp, spec, sl);
    int ml = (int)(close - bar - 1); if (ml > 63) ml = 63; if (ml < 0) ml = 0;
    memcpy(msg, bar + 1, ml);
    int rel = 0, hh = 0, mm = 0;
    if (strchr(sp, ':')) sscanf(sp, "%d:%d", &hh, &mm);
    else rel = atoi(sp);
    if (msg[0]) clock_add_reminder(rel, hh, mm, msg);
    memmove(p, close + 1, strlen(close + 1) + 1);   /* 删掉标签 */
}

/* ===================== 入口 ===================== */
void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    char ln[64];              /* 屏幕日志临时行 */
    led_init();
    myiic_init();
    xl9555_init();
    face_init();              /* LCD + 表情(此时眼睛暂停) */
    cjk_init();               /* 中文字库(待办页等用) */
    face_boot_begin();        /* 屏幕进入开机日志模式 */
    face_boot_log("DeskPet booting...", 0);
    face_boot_log("Audio codec init...", 0);
    while (es8388_init()) {
        ESP_LOGE(TAG, "ES8388 初始化失败，重试...");
        face_boot_log("ES8388 FAIL, retry", 2);
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    /* ---- SD1: 从 SD 卡读配置 ---- */
    face_boot_log("Reading SD config...", 0);
    while (cfg_load_from_sd(&g_cfg) != 0) {
        ESP_LOGE(TAG, "读取 SD 配置失败，5 秒后重试（请确认 SD 已插好、根目录有 deskpet.json）");
        face_boot_log("SD config FAIL!", 2);
        face_boot_log("check deskpet.json", 2);
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
    face_boot_log("SD config OK", 1);
    ESP_LOGI(TAG, "==== 配置已从 SD 读取 ====");
    ESP_LOGI(TAG, "WiFi SSID : %s", g_cfg.wifi_ssid);
    ESP_LOGI(TAG, "ARK Key   : %.6s***(%d 位)", g_cfg.ark_key, (int)strlen(g_cfg.ark_key));
    ESP_LOGI(TAG, "LLM       : %s", g_cfg.llm_endpoint);
    ESP_LOGI(TAG, "火山 App  : %s", g_cfg.volc_app);
    ESP_LOGI(TAG, "火山 Token: %.6s***(%d 位)", g_cfg.volc_token, (int)strlen(g_cfg.volc_token));
    ESP_LOGI(TAG, "名字      : %s", g_cfg.pet_name);
    ESP_LOGI(TAG, "唤醒词    : %s", g_cfg.wake_word);
    ESP_LOGI(TAG, "音色      : %s", g_cfg.speaker);
    ESP_LOGI(TAG, "TTS资源   : %s", g_cfg.tts_resource);
    ESP_LOGI(TAG, "采样率    : %d", g_cfg.sample_rate);
    ESP_LOGI(TAG, "人格      : %s", g_cfg.persona[0] ? g_cfg.persona : "(默认)");

    mem_set_max(g_cfg.mem_rounds * 2);   /* 记忆轮数(每轮2条) */
    mem_load();   /* 从 SD 载入多轮记忆 */
    /* 时钟页自定义背景图(SD 上 clockbg.bin, 320x240 RGB565) */
    {
        FILE *bf = fopen("/0:/clockbg.bin", "rb");
        if (bf) {
            size_t need = (size_t)320 * 240 * 2;
            uint16_t *bg = heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
            if (bg && fread(bg, 1, need, bf) == need) { face_set_clockbg(bg); ESP_LOGI(TAG, "时钟背景图已加载"); }
            else if (bg) free(bg);
            fclose(bf);
        }
    }
    /* 应用表情配置(face_init 已用默认启动, 这里按 SD 覆盖) */
    face_configure((uint16_t)strtol(g_cfg.eye_color, NULL, 16), g_cfg.eye_size_pct, g_cfg.eye_blink, g_cfg.eye_idle);
    if (g_cfg.wake_enable) g_cfg.sample_rate = 16000;   /* 唤醒需 16kHz */
    audio_codec_cfg(g_cfg.sample_rate, g_cfg.spk_vol, g_cfg.mic_gain);
    xl9555_pin_write(SPK_EN_IO, 0); /* 打开喇叭功放 */

    snprintf(ln, sizeof(ln), "Voice: %.22s", g_cfg.speaker); face_boot_log(ln, 0);
    snprintf(ln, sizeof(ln), "Wake: %s", g_cfg.wake_word);   face_boot_log(ln, 0);
    snprintf(ln, sizeof(ln), "Rate: %d", g_cfg.sample_rate); face_boot_log(ln, 0);

    /* 开机 2 秒内按 KEY0 进入板载配网界面 */
    face_boot_log("Press KEY0 = WiFi setup", 0);
    for (int i = 0; i < 40; i++) {
        if (xl9555_pin_read(KEY0_IO) == 0) { ui_setup_run(&g_cfg); esp_restart(); }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    ESP_LOGI(TAG, "连接 WiFi: %s ...", g_cfg.wifi_ssid);
    snprintf(ln, sizeof(ln), "WiFi: %.24s", g_cfg.wifi_ssid); face_boot_log(ln, 0);
    if (!wifi_init_sta(g_cfg.wifi_ssid, g_cfg.wifi_pass)) {
        ESP_LOGE(TAG, "WiFi 连接超时(检查 SD 里的 wifi_ssid/wifi_pass)");
        face_boot_log("WiFi FAILED!", 2);
        face_boot_log("entering setup...", 2);
        vTaskDelay(pdMS_TO_TICKS(1200));
        ui_setup_run(&g_cfg);   /* 直接进配网，存好后重启 */
        esp_restart();
        return;
    }
    ESP_LOGI(TAG, "WiFi 连接成功 ✓");
    face_boot_log("WiFi connected", 1);
    clock_start();   /* NTP 对时 + 待机显示时间 + 提醒调度 */

    /* 名字 & 人格：人格留空则用默认(含名字) */
    const char *name = g_cfg.pet_name[0] ? g_cfg.pet_name : "豆豆";
    static char persona_buf[640];
    const char *persona = g_cfg.persona;
    if (!persona[0]) {
        snprintf(persona_buf, sizeof(persona_buf),
                 "你是一只名叫%s的桌面电子宠物，性格活泼机灵、有点小调皮，像个会接梗、懂主人的贴心小伙伴。", name);
        persona = persona_buf;
    }
    /* 开机不再自动语音问候(用户要求安静开机) */

    /* ---- SD3: 按 BOOT 录音 → 火山识别 → 复述 ---- */
    gpio_config_t io = { .pin_bit_mask = 1ULL << BOOT_GPIO, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&io);
    int wake_ok = 0;
    if (g_cfg.wake_enable) {
        wake_set_word(g_cfg.wake_word);
        wake_ok = (wake_init() == 0);
        if (wake_ok) wake_set_vad(g_cfg.vad_trail_ms, g_cfg.vad_giveup_ms);
        face_boot_log(wake_ok ? "WakeNet OK" : "WakeNet FAIL", wake_ok ? 1 : 2);
    }
    ESP_LOGI(TAG, "==== 就绪：%s 开始对话 ====", wake_ok ? "说唤醒词或按BOOT" : "(唤醒关/未启用)按BOOT");
    ESP_LOGI(TAG, "空闲内部内存=%d KB(TLS握手需足够)", (int)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    face_boot_log("READY!", 1);
    vTaskDelay(pdMS_TO_TICKS(800));   /* 让用户瞄一眼日志 */
    face_run();                       /* 结束日志，切到眼睛 */
    face_show(FACE_IDLE);
    motion_init();                    /* 体感互动(敲/摇/拿起) */
    static char text[512];
    static char reply[1536];   /* 加大,避免长回复被截断(中文约500字) */
    char due[64];
    while (1) {
        /* 到期提醒(空闲时播报) */
        if (clock_take_due(due, sizeof(due))) {
            motion_set_busy(true);
            xl9555_pin_write(SPK_EN_IO, 0);   /* 开喇叭功放, 用语音播报(不再用蜂鸣器) */
            face_show(FACE_HAPPY);
            char say[128];
            snprintf(say, sizeof(say), "叮咚～主人，时间到啦，记得%s哦！", due);
            face_set_talking(true);
            volc_tts_say(say, g_cfg.volc_app, g_cfg.volc_token, g_cfg.speaker, g_cfg.sample_rate, g_cfg.tts_resource);
            face_set_talking(false);
            face_show(FACE_IDLE);
            motion_set_busy(false);
            wake_reset();
        }
        /* KEY1: 单击=大时钟/眼睛, 双击=待办提醒页 */
        static int k1prev = 1;
        static int64_t k1_first = 0;
        static int k1_cnt = 0;
        int64_t nowms = esp_timer_get_time() / 1000;
        int k1 = xl9555_pin_read(KEY1_IO);
        if (k1 == 0 && k1prev == 1) {              /* 按下沿 */
            if (k1_cnt == 0) { k1_cnt = 1; k1_first = nowms; }
            else k1_cnt = 2;
        }
        k1prev = k1;
        if (k1_cnt > 0 && nowms - k1_first > 350) {   /* 双击判定窗口结束 */
            if (k1_cnt >= 2) face_set_mode(face_get_mode() == 2 ? 0 : 2);  /* 双击:待办<->眼睛 */
            else             face_set_mode(face_get_mode() == 1 ? 0 : 1);  /* 单击:时钟<->眼睛 */
            k1_cnt = 0;
        }

        /* 待办页: KEY2 选择下一条, KEY3 删除选中条 */
        static int k2prev = 1, k3prev = 1;
        int k2 = xl9555_pin_read(KEY2_IO), k3 = xl9555_pin_read(KEY3_IO);
        if (face_get_mode() == 2) {
            if (k2 == 0 && k2prev == 1) face_agenda_move(1);
            if (k3 == 0 && k3prev == 1) { clock_delete_index(face_agenda_sel()); face_agenda_move(0); face_refresh(); }
        }
        k2prev = k2; k3prev = k3;

        bool trig = (gpio_get_level(BOOT_GPIO) == 0);
        if (!trig && wake_ok) trig = wake_listen_step();
        if (trig) {
            motion_set_busy(true);    /* 对话期间暂停体感反应 */
            face_set_mode(0);            /* 对话时切回眼睛/表情 */
            face_set_status("我在听…");
            face_show(FACE_LISTEN);
            int rr = -1;
            if (wake_ok) {                       /* VAD 动态收音：说多久收多久，停顿自动结束 */
                uint8_t *pcm = NULL; size_t plen = 0;
                face_set_status("录音中…");
                if (wake_capture(&pcm, &plen, g_cfg.vad_max_ms) == 0) {
                    face_set_status("识别中…");
                    rr = volc_asr_recognize_pcm(text, sizeof(text), g_cfg.volc_app, g_cfg.volc_token, g_cfg.sample_rate, pcm, plen);
                    free(pcm);
                }
            } else {                             /* 无 AFE 兜底：固定录音 */
                face_set_status("录音中…");
                rr = volc_asr_recognize(text, sizeof(text), g_cfg.volc_app, g_cfg.volc_token, g_cfg.sample_rate);
            }
            xl9555_pin_write(SPK_EN_IO, 0);  /* 确保喇叭开着以便播放回复 */
            if (rr == 0 && text[0]) {
                ESP_LOGI(TAG, ">>> 你说: %s", text);
                face_set_status("思考中…");
                face_show(FACE_THINK);
                int dr = doubao_chat(text, persona, g_cfg.reply_style, g_cfg.ark_key, g_cfg.llm_endpoint, reply, sizeof(reply));
                if (dr == 0) {
                    take_reminder(reply);               /* 解析定提醒标签并去掉 */
                    face_t emo = take_emotion(reply);   /* 取情绪标签并从文本删掉 */
                    ESP_LOGI(TAG, "<<< 豆豆[emo=%d]: %s", (int)emo, reply);
                    mem_add("user", text);       /* 存多轮记忆(已去标签) */
                    mem_add("assistant", reply);
                    face_set_status("说话中…");
                    face_show(emo);              /* 表情跟随回复情绪 */
                    face_set_talking(true);
                    volc_tts_say(reply, g_cfg.volc_app, g_cfg.volc_token, g_cfg.speaker, g_cfg.sample_rate, g_cfg.tts_resource);
                    face_set_talking(false);
                } else {
                    ESP_LOGE(TAG, "豆包失败(%d)", dr);
                    face_set_status("出错了");
                    face_show(FACE_SAD);
                    face_set_talking(true);
                    volc_tts_say("呜，我脑子有点短路了", g_cfg.volc_app, g_cfg.volc_token, g_cfg.speaker, g_cfg.sample_rate, g_cfg.tts_resource);
                    face_set_talking(false);
                }
            } else {
                ESP_LOGW(TAG, "没听清(rr=%d)", rr);
                face_set_status("没听清");
                face_show(FACE_SAD);
                face_set_talking(true);
                volc_tts_say("没听清呢，再说一遍嘛", g_cfg.volc_app, g_cfg.volc_token, g_cfg.speaker, g_cfg.sample_rate, g_cfg.tts_resource);
                face_set_talking(false);
            }
            vTaskDelay(pdMS_TO_TICKS(1200));
            face_set_status("");          /* 清除状态栏 */
            face_show(FACE_IDLE);
            wake_reset();
            while (gpio_get_level(BOOT_GPIO) == 0) vTaskDelay(pdMS_TO_TICKS(20));
            motion_set_busy(false);   /* 恢复体感反应 */
        }
        if (!wake_ok) vTaskDelay(pdMS_TO_TICKS(50));
    }
}
