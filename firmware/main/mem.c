#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "mem";
#define MEM_PATH "/0:/memory.json"
#define MAX_MSGS 8           /* 最近 N 条(≈4 轮) */

static cJSON *g_hist = NULL;

void mem_load(void) {
    FILE *f = fopen(MEM_PATH, "r");
    if (f) {
        char *buf = malloc(8192);
        if (buf) {
            size_t n = fread(buf, 1, 8191, f);
            buf[n] = 0;
            cJSON *a = cJSON_Parse(buf);
            if (cJSON_IsArray(a)) g_hist = a;
            else if (a) cJSON_Delete(a);
            free(buf);
        }
        fclose(f);
    }
    if (!g_hist) g_hist = cJSON_CreateArray();
    ESP_LOGI(TAG, "载入历史 %d 条", cJSON_GetArraySize(g_hist));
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
    while (cJSON_GetArraySize(g_hist) > MAX_MSGS)
        cJSON_DeleteItemFromArray(g_hist, 0);
    mem_save();
}
