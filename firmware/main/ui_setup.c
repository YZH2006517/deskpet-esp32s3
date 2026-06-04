#include "ui_setup.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "face.h"
#include "xl9555.h"

static const char *TAG = "setup";

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BG     RGB(12, 18, 38)
#define C_ACCENT RGB(120, 230, 255)
#define C_TEXT   RGB(222, 230, 244)
#define C_DIM    RGB(120, 150, 190)
#define C_HILITE RGB(40, 100, 175)
#define C_FIELD  RGB(26, 36, 64)
#define C_OK     RGB(90, 230, 160)

/* 软键盘字符表(可输入 WiFi 名/密码常用字符) */
static const char KB[] =
    "abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.-_@#$!%&*+ ";
#define COLS 13

enum { BTN_NONE, BTN_L, BTN_R, BTN_U, BTN_D, BTN_OK };

/* 边沿检测：每次新按下返回一次键值 */
static int poll_button(void) {
    static bool held = false;
    int act = BTN_NONE;
    if (xl9555_pin_read(KEY0_IO) == 0)      act = BTN_L;
    else if (xl9555_pin_read(KEY1_IO) == 0) act = BTN_R;
    else if (xl9555_pin_read(KEY2_IO) == 0) act = BTN_U;
    else if (xl9555_pin_read(KEY3_IO) == 0) act = BTN_D;
    else if (gpio_get_level(GPIO_NUM_0) == 0) act = BTN_OK;

    if (act != BTN_NONE) {
        if (!held) { held = true; return act; }
        return BTN_NONE;
    }
    held = false;
    return BTN_NONE;
}

static void draw(int field, const char *ssid, const char *pass, int cur, int klen, int total) {
    int W = face_w();
    face_fb_fill(C_BG);

    const char *title = "WiFi Setup";
    face_fb_text((W - face_fb_text_w(title, 16)) / 2, 6, title, 16, C_ACCENT);
    face_fb_text(4, 26, "K0<  K1>  K2^  K3v   BOOT=OK", 12, C_DIM);

    /* 两个字段框 */
    char line[80];
    face_fb_rect(4, 42, W - 8, 18, field == 0 ? C_HILITE : C_FIELD);
    snprintf(line, sizeof(line), "SSID: %s%s", ssid, field == 0 ? "_" : "");
    face_fb_text(8, 44, line, 12, C_TEXT);

    face_fb_rect(4, 62, W - 8, 18, field == 1 ? C_HILITE : C_FIELD);
    snprintf(line, sizeof(line), "PASS: %s%s", pass, field == 1 ? "_" : "");
    face_fb_text(8, 64, line, 12, C_TEXT);

    /* 键盘格 */
    int cw = W / COLS, x0 = (W - cw * COLS) / 2, gy = 90, chh = 22;
    for (int i = 0; i < total; i++) {
        int r = i / COLS, c = i % COLS;
        int x = x0 + c * cw, y = gy + r * chh;
        if (i == cur) face_fb_rect(x + 1, y, cw - 2, chh - 2, C_ACCENT);
        uint16_t tc = (i == cur) ? C_BG : C_TEXT;
        if (i < klen) {
            char ch[2] = { KB[i], 0 };
            face_fb_text(x + (cw - 8) / 2, y + 3, ch, 16, tc);
        } else {
            const char *lab = (i == klen) ? "DEL" : (field == 0 ? "NEXT" : "SAVE");
            face_fb_text(x + (cw - face_fb_text_w(lab, 12)) / 2, y + 5, lab, 12,
                         (i == cur) ? C_BG : (i == klen ? C_DIM : C_OK));
        }
    }
    face_fb_push();
}

void ui_setup_run(deskpet_cfg_t *cfg) {
    /* BOOT 作确定键 */
    gpio_config_t io = { .pin_bit_mask = 1ULL << GPIO_NUM_0, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&io);

    char ssid[64], pass[64];
    strncpy(ssid, cfg->wifi_ssid, sizeof(ssid) - 1); ssid[sizeof(ssid) - 1] = 0;
    strncpy(pass, cfg->wifi_pass, sizeof(pass) - 1); pass[sizeof(pass) - 1] = 0;

    int klen = (int)strlen(KB);
    int total = klen + 2;          /* +DEL +NEXT/SAVE */
    int del_idx = klen, ok_idx = klen + 1;
    int field = 0, cur = 0;

    ESP_LOGI(TAG, "进入配网界面");
    draw(field, ssid, pass, cur, klen, total);

    /* 等所有键松开，避免触发键带进来 */
    while (poll_button() != BTN_NONE) vTaskDelay(pdMS_TO_TICKS(20));

    while (1) {
        int b = poll_button();
        if (b == BTN_NONE) { vTaskDelay(pdMS_TO_TICKS(35)); continue; }

        if (b == BTN_L && cur > 0) cur--;
        else if (b == BTN_R && cur < total - 1) cur++;
        else if (b == BTN_U && cur - COLS >= 0) cur -= COLS;
        else if (b == BTN_D && cur + COLS < total) cur += COLS;
        else if (b == BTN_OK) {
            char *buf = (field == 0) ? ssid : pass;
            size_t cap = (field == 0) ? sizeof(ssid) : sizeof(pass);
            if (cur < klen) {
                size_t l = strlen(buf);
                if (l < cap - 1) { buf[l] = KB[cur]; buf[l + 1] = 0; }
            } else if (cur == del_idx) {
                size_t l = strlen(buf);
                if (l > 0) buf[l - 1] = 0;
            } else if (cur == ok_idx) {
                if (field == 0) { field = 1; cur = 0; }   /* SSID -> 密码 */
                else {                                     /* 保存 */
                    strncpy(cfg->wifi_ssid, ssid, sizeof(cfg->wifi_ssid) - 1);
                    cfg->wifi_ssid[sizeof(cfg->wifi_ssid) - 1] = 0;
                    strncpy(cfg->wifi_pass, pass, sizeof(cfg->wifi_pass) - 1);
                    cfg->wifi_pass[sizeof(cfg->wifi_pass) - 1] = 0;
                    int rc = cfg_save_to_sd(cfg);
                    face_fb_fill(C_BG);
                    int W = face_w();
                    const char *m = (rc == 0) ? "Saved! Rebooting..." : "SAVE FAILED (SD?)";
                    face_fb_text((W - face_fb_text_w(m, 16)) / 2, face_h() / 2 - 8, m, 16,
                                 rc == 0 ? C_OK : RGB(255, 110, 110));
                    face_fb_push();
                    vTaskDelay(pdMS_TO_TICKS(1500));
                    return;
                }
            }
        }
        draw(field, ssid, pass, cur, klen, total);
    }
}
