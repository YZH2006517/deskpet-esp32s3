#include "clock.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "cJSON.h"
#include "face.h"

static const char *TAG = "clock";
#define REM_PATH "/0:/reminders.json"
static SemaphoreHandle_t s_mtx;

typedef struct {
    bool active;
    bool daily;          /* true=每天 hh:mm; false=相对(到 target 触发一次) */
    time_t target;       /* 相对提醒的绝对时间 */
    int hh, mm;
    int last_day;        /* 每日提醒上次触发的 yday, 防同分钟重复 */
    char msg[64];
} reminder_t;

#define MAXR 8
static reminder_t s_rem[MAXR];

/* 到期队列 */
static char s_due[4][64];
static volatile int s_due_head = 0, s_due_tail = 0;

bool clock_synced(void) {
    time_t now = time(NULL);
    struct tm t; localtime_r(&now, &t);
    return (t.tm_year + 1900) >= 2024;
}

/* 调用方需持有 s_mtx */
static void reminders_save_locked(void) {
    cJSON *arr = cJSON_CreateArray();
    for (int i = 0; i < MAXR; i++) {
        if (!s_rem[i].active) continue;
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "daily", s_rem[i].daily);
        cJSON_AddNumberToObject(o, "target", (double)s_rem[i].target);
        cJSON_AddNumberToObject(o, "hh", s_rem[i].hh);
        cJSON_AddNumberToObject(o, "mm", s_rem[i].mm);
        cJSON_AddStringToObject(o, "msg", s_rem[i].msg);
        cJSON_AddItemToArray(arr, o);
    }
    char *txt = cJSON_PrintUnformatted(arr);
    cJSON_Delete(arr);
    if (txt) {
        FILE *f = fopen(REM_PATH, "w");
        if (f) { fputs(txt, f); fclose(f); }
        free(txt);
    }
}

static void reminders_load(void) {
    FILE *f = fopen(REM_PATH, "r");
    if (!f) return;
    char *buf = malloc(2048);
    if (!buf) { fclose(f); return; }
    size_t n = fread(buf, 1, 2047, f);
    fclose(f);
    buf[n] = 0;
    cJSON *arr = cJSON_Parse(buf);
    free(buf);
    if (!arr) return;
    int cnt = cJSON_GetArraySize(arr), slot = 0;
    for (int i = 0; i < cnt && slot < MAXR; i++) {
        cJSON *o = cJSON_GetArrayItem(arr, i);
        cJSON *jd = cJSON_GetObjectItem(o, "daily");
        cJSON *jt = cJSON_GetObjectItem(o, "target");
        cJSON *jh = cJSON_GetObjectItem(o, "hh");
        cJSON *jm = cJSON_GetObjectItem(o, "mm");
        cJSON *js = cJSON_GetObjectItem(o, "msg");
        if (!cJSON_IsString(js)) continue;
        s_rem[slot].active = true;
        s_rem[slot].daily = cJSON_IsTrue(jd);
        s_rem[slot].target = (time_t)(jt ? jt->valuedouble : 0);
        s_rem[slot].hh = jh ? jh->valueint : 0;
        s_rem[slot].mm = jm ? jm->valueint : 0;
        s_rem[slot].last_day = -1;
        strncpy(s_rem[slot].msg, js->valuestring, sizeof(s_rem[slot].msg) - 1);
        s_rem[slot].msg[sizeof(s_rem[slot].msg) - 1] = 0;
        slot++;
    }
    cJSON_Delete(arr);
    ESP_LOGI(TAG, "载入 %d 条提醒", slot);
}

int clock_add_reminder(int rel_sec, int hh, int mm, const char *msg) {
    int ret = -1;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < MAXR; i++) {
        if (!s_rem[i].active) {
            s_rem[i].active = true;
            if (rel_sec > 0) { s_rem[i].daily = false; s_rem[i].target = time(NULL) + rel_sec; }
            else { s_rem[i].daily = true; s_rem[i].hh = hh; s_rem[i].mm = mm; s_rem[i].last_day = -1; }
            strncpy(s_rem[i].msg, msg, sizeof(s_rem[i].msg) - 1);
            s_rem[i].msg[sizeof(s_rem[i].msg) - 1] = 0;
            ESP_LOGI(TAG, "新提醒[%d] rel=%d %02d:%02d msg=%s", i, rel_sec, hh, mm, msg);
            reminders_save_locked();
            ret = 0;
            break;
        }
    }
    xSemaphoreGive(s_mtx);
    return ret;
}

bool clock_take_due(char *msg, size_t n) {
    if (s_due_head == s_due_tail) return false;
    strncpy(msg, s_due[s_due_tail], n - 1);
    msg[n - 1] = 0;
    s_due_tail = (s_due_tail + 1) % 4;
    return true;
}

int clock_get_agenda(char out[][64], int max) {
    int n = 0;
    time_t now = time(NULL);
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < MAXR && n < max; i++) {
        if (!s_rem[i].active) continue;
        if (s_rem[i].daily) {
            snprintf(out[n], 64, "%.30s 每天%02d:%02d", s_rem[i].msg, s_rem[i].hh, s_rem[i].mm);
        } else {
            long rem = (long)(s_rem[i].target - now);
            if (rem < 0) rem = 0;
            int hh = rem / 3600, mm = (rem % 3600) / 60, ss = rem % 60;
            if (hh > 0) snprintf(out[n], 64, "%.24s 还有%d:%02d:%02d", s_rem[i].msg, hh, mm, ss);
            else        snprintf(out[n], 64, "%.30s 还有%02d:%02d", s_rem[i].msg, mm, ss);
        }
        n++;
    }
    xSemaphoreGive(s_mtx);
    return n;
}

int clock_count(void) {
    int c = 0;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < MAXR; i++) if (s_rem[i].active) c++;
    xSemaphoreGive(s_mtx);
    return c;
}

int clock_delete_index(int n) {
    int ret = -1, c = 0;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < MAXR; i++) {
        if (!s_rem[i].active) continue;
        if (c == n) { s_rem[i].active = false; reminders_save_locked(); ret = 0; break; }
        c++;
    }
    xSemaphoreGive(s_mtx);
    return ret;
}

static void push_due(const char *msg) {
    int nh = (s_due_head + 1) % 4;
    if (nh == s_due_tail) return;   /* 满了丢弃 */
    strncpy(s_due[s_due_head], msg, 63);
    s_due[s_due_head][63] = 0;
    s_due_head = nh;
}

static void clock_task(void *arg) {
    while (1) {
        time_t now = time(NULL);
        struct tm t; localtime_r(&now, &t);
        bool ok = (t.tm_year + 1900) >= 2024;

        /* 刷新屏上时间 */
        if (ok) {
            static const char *wd[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
            char date[16];
            snprintf(date, sizeof(date), "%02d-%02d %s", t.tm_mon + 1, t.tm_mday, wd[t.tm_wday % 7]);
            face_set_time(t.tm_hour, t.tm_min, t.tm_sec, date);
        } else {
            face_set_time(-1, 0, 0, "");
        }

        /* 检查提醒 */
        if (ok) {
            xSemaphoreTake(s_mtx, portMAX_DELAY);
            bool changed = false;
            for (int i = 0; i < MAXR; i++) {
                if (!s_rem[i].active) continue;
                if (s_rem[i].daily) {
                    if (t.tm_hour == s_rem[i].hh && t.tm_min == s_rem[i].mm && s_rem[i].last_day != t.tm_yday) {
                        s_rem[i].last_day = t.tm_yday;
                        push_due(s_rem[i].msg);
                    }
                } else if (now >= s_rem[i].target) {
                    s_rem[i].active = false;
                    push_due(s_rem[i].msg);
                    changed = true;
                }
            }
            if (changed) reminders_save_locked();   /* 一次性提醒触发后从SD移除 */
            xSemaphoreGive(s_mtx);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void clock_start(void) {
    s_mtx = xSemaphoreCreateMutex();
    reminders_load();   /* 从 SD 恢复提醒 */
    setenv("TZ", "CST-8", 1);
    tzset();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();
    xTaskCreatePinnedToCore(clock_task, "clock", 3072, NULL, 3, NULL, 1);
    ESP_LOGI(TAG, "SNTP 已启动(ntp.aliyun.com)");
}
