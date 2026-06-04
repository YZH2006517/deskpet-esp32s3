#include "cjkfont.h"
#include "esp_partition.h"
#include "esp_log.h"

static const char *TAG = "cjkfont";
#define CJK_LO 0x3000
#define CJK_HI 0x9FFF

static const uint8_t *s_font = NULL;   /* mmap 后的字库基址 */

bool cjk_init(void) {
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "cjkfont");
    if (!p) { ESP_LOGW(TAG, "未找到 cjkfont 分区(中文不显示)"); return false; }
    esp_partition_mmap_handle_t h;
    const void *ptr = NULL;
    if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &ptr, &h) != ESP_OK) {
        ESP_LOGW(TAG, "字库 mmap 失败");
        return false;
    }
    s_font = (const uint8_t *)ptr;
    ESP_LOGI(TAG, "中文字库就绪(%u 字)", (unsigned)((CJK_HI - CJK_LO + 1)));
    return true;
}

const uint8_t *cjk_glyph(uint32_t cp) {
    if (!s_font || cp < CJK_LO || cp > CJK_HI) return NULL;
    return s_font + (size_t)(cp - CJK_LO) * 32;
}
