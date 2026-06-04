#include "motion.h"
#include <math.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "myiic.h"      /* bus_handle */
#include "xl9555.h"     /* BEEP_IO / LCD_BL_IO */
#include "face.h"

static const char *TAG = "motion";
#define QMA_ADDR  0x12
#define AP_ADDR   0x1E
#define SLEEP_MS  90000   /* 无人/无动作多久后睡觉 */
#define PS_NEAR   150     /* 接近传感器阈值(越大越近) */

static i2c_master_dev_handle_t s_qma, s_ap;
static volatile bool s_busy = false;
static volatile bool s_wake_req = false;
static bool s_ap_ok = false;

/* ---- QMA6100P ---- */
static esp_err_t qrd(uint8_t reg, uint8_t *d, size_t n) { return i2c_master_transmit_receive(s_qma, &reg, 1, d, n, 100); }
static esp_err_t qwr(uint8_t reg, uint8_t v) { uint8_t b[2] = { reg, v }; return i2c_master_transmit(s_qma, b, 2, 100); }

static float read_gmag(void) {
    uint8_t b[6];
    if (qrd(0x01, b, 6) != ESP_OK) return 9.8f;
    short rx = (short)((b[1] << 8) | b[0]);
    short ry = (short)((b[3] << 8) | b[2]);
    short rz = (short)((b[5] << 8) | b[4]);
    float ax = (float)((rx >> 2) * 9.8f) / 1024.0f;
    float ay = (float)((ry >> 2) * 9.8f) / 1024.0f;
    float az = (float)((rz >> 2) * 9.8f) / 1024.0f;
    return sqrtf(ax * ax + ay * ay + az * az);
}

/* ---- AP3216C 接近/光感 ---- */
static esp_err_t ap_wr(uint8_t reg, uint8_t v) { uint8_t b[2] = { reg, v }; return i2c_master_transmit(s_ap, b, 2, 100); }
static int ap_rd1(uint8_t reg) { uint8_t d = 0; if (i2c_master_transmit_receive(s_ap, &reg, 1, &d, 1, 100) != ESP_OK) return -1; return d; }

static int read_ps(void) {                 /* 接近值: 越大越近; 无效返回0 */
    int lo = ap_rd1(0x0E), hi = ap_rd1(0x0F);
    if (lo < 0 || hi < 0 || (lo & 0x40)) return 0;
    return ((hi & 0x3F) << 4) | (lo & 0x0F);
}

static void backlight(int on) { xl9555_pin_write(LCD_BL_IO, on ? 1 : 0); }

static void motion_task(void *arg) {
    float prev = read_gmag();
    int64_t last_react = 0, stage_t = 0, last_active, sleep_t = 0;
    int stage = 0, ps_div = 0, ps = 0;
    bool asleep = false, bl_off = false;
    last_active = esp_timer_get_time() / 1000;

    while (1) {
        int64_t now = esp_timer_get_time() / 1000;
        float g = read_gmag();
        float dev = fabsf(g - prev);
        prev = g;
        if (s_ap_ok && (++ps_div % 8 == 0)) ps = read_ps();   /* ~200ms 读一次接近 */

        bool near = ps > PS_NEAR;
        bool disturb = (g > 14.0f || g < 5.0f || dev > 6.0f);

        /* 有活动(对话/靠近/动了/被唤醒) → 保持清醒并刷新计时 */
        if (s_busy || near || disturb || s_wake_req) {
            last_active = now;
            if (asleep) { backlight(1); face_show(FACE_IDLE); asleep = false; bl_off = false; }
            s_wake_req = false;
        }

        if (!asleep) {
            if (!s_busy && now - last_active > SLEEP_MS) {     /* 进入睡眠 */
                asleep = true; sleep_t = now; bl_off = false; stage = 0;
                face_show(FACE_SLEEP);
            } else if (!s_busy) {                              /* 清醒时的敲击/摇晃反应 */
                if (stage == 0 && now - last_react > 1600 && disturb) {
                    last_react = now; face_show(FACE_SURPRISE); stage = 1; stage_t = now;
                } else if (stage == 1 && now - stage_t > 700) {
                    face_show(FACE_HAPPY); stage = 2; stage_t = now;
                } else if (stage == 2 && now - stage_t > 900) {
                    face_show(FACE_IDLE); stage = 0;
                }
            } else {
                stage = 0;
            }
        } else {
            if (!bl_off && now - sleep_t > 2500) { backlight(0); bl_off = true; }  /* 睡着2.5s后熄屏 */
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

void motion_set_busy(bool busy) { s_busy = busy; if (busy) s_wake_req = true; }

void motion_init(void) {
    xl9555_pin_write(BEEP_IO, 1);   /* 蜂鸣器静音 */

    /* QMA6100P 加速度计 */
    i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = QMA_ADDR, .scl_speed_hz = 400000 };
    if (i2c_master_bus_add_device(bus_handle, &dc, &s_qma) != ESP_OK) { ESP_LOGW(TAG, "QMA 挂载失败"); return; }
    uint8_t id = 0;
    qrd(0x00, &id, 1);
    qwr(0x36, 0xB6); vTaskDelay(pdMS_TO_TICKS(5));
    qwr(0x36, 0x00); vTaskDelay(pdMS_TO_TICKS(10));
    qrd(0x00, &id, 1);
    qwr(0x11, 0x80); qwr(0x11, 0x84); qwr(0x4a, 0x20); qwr(0x56, 0x01);
    qwr(0x5f, 0x80); vTaskDelay(pdMS_TO_TICKS(1)); qwr(0x5f, 0x00); vTaskDelay(pdMS_TO_TICKS(10));
    qwr(0x0f, 0x04); qwr(0x10, 0x00); qwr(0x11, 0x84);
    if ((id & 0xF0) != 0x90) { ESP_LOGW(TAG, "QMA ID=0x%02x 异常,跳过体感", id); return; }

    /* AP3216C 接近/光感(可选) */
    i2c_device_config_t da = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = AP_ADDR, .scl_speed_hz = 400000 };
    if (i2c_master_bus_add_device(bus_handle, &da, &s_ap) == ESP_OK) {
        ap_wr(0x00, 0x04); vTaskDelay(pdMS_TO_TICKS(50));
        ap_wr(0x00, 0x03); vTaskDelay(pdMS_TO_TICKS(10));
        if (ap_rd1(0x00) == 0x03) { s_ap_ok = true; ESP_LOGI(TAG, "AP3216C 就绪, 接近感应/自动睡眠开启"); }
        else ESP_LOGW(TAG, "AP3216C 未就绪(仅靠动作/对话唤醒)");
    }

    ESP_LOGI(TAG, "体感就绪(QMA ID=0x%02x)", id);
    xTaskCreatePinnedToCore(motion_task, "motion", 3072, NULL, 3, NULL, 1);
}
