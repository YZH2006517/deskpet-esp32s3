#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "mem";
#define MEM_PATH "/0:/memory.json"

static cJSON *g_hist = NULL;
static int s_max_msgs = 8;    /* 最近 N 条(默认≈4 轮), 可由 mem_set_max 配置 */

void mem_set_max(int msgs) {
    if (msgs < 2) msgs = 2;
    if (msgs > 40) msgs = 40;
    s_max_msgs = msgs;
}

void mem_load(void) {
    FILE *f = fopen(MEM_PATH, "r");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz < 0) sz = 0;
        if (sz > 64 * 1024) sz = 64 * 1024;        /* 安全上限,按实际大小读不再固定8K */
        char *buf = malloc((size_t)sz + 1);
        if (buf) {
            size_t n = fread(buf, 1, (size_t)sz, f);
            buf[n] = 0;
            cJSON *a = cJSON_Parse(buf);
            if (cJSON_IsArray(a)) g_hist = a;
            else if (a) cJSON_Delete(a);
            free(buf);
        }
        fclose(f);
    }
    if (!g_hist) g_hist = cJSON_CreateArray();
    while (cJSON_GetArraySize(g_hist) > s_max_msgs)   /* 按当前上限裁剪 */
        cJSON_DeleteItemFromArray(g_hist, 0);
    ESP_LOGI(TAG, "载入历史 %d 条(上限 %d)", cJSON_GetArraySize(g_hist), s_max_msgs);
}

cJSON *mem_array(void) { return g_hist; }

static void mem_save(void) {
    char *s = cJSON_PrintUnformatted(g_hist);
    if (!s) return;
    FILE *f = fopen(MEM_PATH, "w");
    if (f) { fwrite(s, 1, strlen(s), f); fclose(f); }
    free(s);
}

void mem_add(const char *role, const char *content) {
    if (!g_hist) g_hist = cJSON_CreateArray();
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "role", role);
    cJSON_AddStringToObject(o, "content", content);
    cJSON_AddItemToArray(g_hist, o);
    while (cJSON_GetArraySize(g_hist) > s_max_msgs)
        cJSON_DeleteItemFromArray(g_hist, 0);
    mem_save();
}
