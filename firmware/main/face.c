/**
 * @file face.c
 * @brief RoboEyes 移植到 ST7789。运行时按真实分辨率居中；颜色/大小/眨眼/游移可配。
 *        PSRAM 整屏渲染 → 分带 memcpy 到内部 DMA 缓冲、每带等传输完成再推(防撕裂)。
 *        原库: https://github.com/FluxGarage/RoboEyes
 */
#include "face.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "my_spi.h"
#include "spilcd.h"
#include "clock.h"
#include "cjkfont.h"
#include "clockfont.h"

#define BG    0x0000
#define BAND  16          /* LCD 分带高度(越小越省内部DMA内存, 给TLS留余量) */

extern uint8_t refresh_done_flag;       /* spilcd 传输完成标志 */

static uint16_t s_eye = 0xFF07;         /* 眼睛颜色(已字节交换, =cyan) */
static bool s_blink_en = true, s_idle_en = true;
static int W, H, EW, EH, ERAD, GAPX, LXX, RXX, CY;
static uint16_t *s_fb, *s_bounce;
static volatile bool s_running = false; /* false=开机日志期(眼睛暂停) true=正常显示眼睛 */
static int  s_mode = 0;                 /* 0=眼睛 1=大时钟 2=待办/提醒 */
static int  s_hh = -1, s_mm = 0, s_ss = 0;
static char s_date[16] = "";
static char s_status[24] = "";          /* 左上角状态栏文字(空=不显示) */
static int  s_agenda_sel = 0;           /* 待办页当前选中项 */
static const uint16_t *s_clockbg = NULL; /* 时钟页背景图(可选) */
/* 原版 RoboEyes 动作动画: 0=无 1=laugh(上下弹) 2=confused(左右晃) 3=talk(说话轻晃) */
static volatile int s_efx = 0;
static int s_efx_frames = 0;             /* laugh/confused 的剩余帧(talk 持续到关闭) */

typedef enum { M_DEFAULT, M_HAPPY, M_TIRED, M_ANGRY, M_SLEEP } mood_t;
static struct {
    mood_t mood; int base_h, cur_h;
    int ox, oy, tox, toy;
    bool autoblink, idle;
    int blink, blink_t, idle_t;
    bool dirty;
} g;

static void compute_geom(int size_pct) {
    if (size_pct < 12) size_pct = 12;
    if (size_pct > 45) size_pct = 45;
    EW = W * size_pct / 100;
    EH = EW;
    ERAD = EW * 30 / 100;
    GAPX = W * 12 / 100;
    int group = 2 * EW + GAPX;
    LXX = (W - group) / 2;
    RXX = LXX + EW + GAPX;
    CY = H / 2;
}

static inline void fhline(int x, int y, int len, uint16_t c) {
    if (y < 0 || y >= H) return;
    if (x < 0) { len += x; x = 0; }
    if (x + len > W) len = W - x;
    if (len <= 0) return;
    uint16_t *p = s_fb + y * W + x;
    for (int i = 0; i < len; i++) p[i] = c;
}
static void fcircle(int cx, int cy, int r, uint16_t c) {
    for (int dy = -r; dy <= r; dy++) {
        int h = (int)sqrtf((float)(r * r - dy * dy));
        fhline(cx - h, cy + dy, 2 * h + 1, c);
    }
}
static void frect(int x0, int y0, int x1, int y1, uint16_t c) {
    for (int y = y0; y <= y1; y++) fhline(x0, y, x1 - x0 + 1, c);
}
static void frrect(int x, int y, int w, int h, int r, uint16_t c) {
    if (h < 2 * r) r = h / 2;
    if (w < 2 * r) r = w / 2;
    frect(x + r, y, x + w - r - 1, y + h - 1, c);
    frect(x, y + r, x + r - 1, y + h - r - 1, c);
    frect(x + w - r, y + r, x + w - 1, y + h - r - 1, c);
    fcircle(x + r, y + r, r, c);
    fcircle(x + w - r - 1, y + r, r, c);
    fcircle(x + r, y + h - r - 1, r, c);
    fcircle(x + w - r - 1, y + h - r - 1, r, c);
}
static void ftri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    int ymin = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int ymax = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    int px[3] = {x0, x1, x2}, py[3] = {y0, y1, y2};
    for (int y = ymin; y <= ymax; y++) {
        int xs[2], n = 0;
        for (int i = 0; i < 3 && n < 2; i++) {
            int j = (i + 1) % 3;
            if ((py[i] <= y && py[j] > y) || (py[j] <= y && py[i] > y))
                xs[n++] = px[i] + (int)((float)(y - py[i]) * (px[j] - px[i]) / (py[j] - py[i]));
        }
        if (n == 2) { if (xs[0] > xs[1]) { int t = xs[0]; xs[0] = xs[1]; xs[1] = t; } fhline(xs[0], y, xs[1] - xs[0] + 1, c); }
    }
}

static void draw_eye(int left_x, int h, bool right) {
    int x = left_x + g.ox;
    int top = CY - h / 2 + g.oy;
    int cx = x + EW / 2;
    frrect(x, top, EW, h, ERAD, s_eye);
    int lid = h * 55 / 100;
    if (g.mood == M_HAPPY) {
        fcircle(cx, top + h + EH / 3, EW * 55 / 100, BG);
    } else if (g.mood == M_TIRED) {
        if (right) ftri(x, top, x + EW, top, x + EW, top + lid, BG);
        else       ftri(x, top, x + EW, top, x, top + lid, BG);
    } else if (g.mood == M_ANGRY) {
        if (right) ftri(x, top, x + EW, top, x, top + lid, BG);
        else       ftri(x, top, x + EW, top, x + EW, top + lid, BG);
    }
}

/* 闭眼(睡觉): 一条粗圆角横杠 */
static void draw_closed(int left_x) {
    int x = left_x + g.ox;
    int cy = CY + g.oy;
    int th = EH * 16 / 100; if (th < 6) th = 6;
    frrect(x, cy - th / 2, EW, th, th / 2, s_eye);
}

/* 把整屏 s_fb 分带推到 LCD(SPI DMA 不能读 PSRAM, 经内部缓冲中转) */
static void push_fb(void) {
    for (int y = 0; y < H; y += BAND) {
        int rows = (H - y < BAND) ? (H - y) : BAND;
        memcpy(s_bounce, s_fb + (size_t)y * W, (size_t)rows * W * sizeof(uint16_t));
        refresh_done_flag = 0;
        esp_lcd_panel_draw_bitmap(panel_handle, 0, y, W, y + rows, s_bounce);
        int to = 0;
        while (refresh_done_flag != 1 && ++to < 200000) { }
    }
}

/* 前置声明(定义在文件后面的开机日志区) */
static inline uint16_t sw(uint16_t c);
static inline uint16_t rgb565(int r, int g_, int b);
static inline void putpx(int x, int y, uint16_t cs);
static void draw_text_fb(int x, int y, const char *s, int size, uint16_t color);
static int  text_w(const char *s, int size);
static void draw_clock_screen(void);
static void draw_agenda_screen(void);

static void render_and_push(void) {
    memset(s_fb, 0, (size_t)W * H * sizeof(uint16_t));
    if (s_mode == 1) { draw_clock_screen(); push_fb(); return; }
    if (s_mode == 2) { draw_agenda_screen(); push_fb(); return; }
    int h = g.cur_h < 8 ? 8 : g.cur_h;
    if (g.mood == M_SLEEP) {
        draw_closed(LXX); draw_closed(RXX);
    } else {
        draw_eye(LXX, h, false);
        draw_eye(RXX, h, true);
    }
    if (s_status[0]) {   /* 左上角状态栏: 小圆点 + 文字 */
        for (int dy = 0; dy < 8; dy++) for (int dx = 0; dx < 8; dx++) putpx(6 + dx, 8 + dy, sw(rgb565(0, 230, 255)));
        draw_text_fb(18, 6, s_status, 16, rgb565(160, 235, 255));
    }
    push_fb();
}

static void anim_task(void *arg) {
    g.dirty = true;
    while (1) {
        if (!s_running) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }  /* 开机日志期暂停画眼睛 */
        int mv = W / 18, mvy = H / 22;
        bool moving = false;
        if (g.ox != g.tox) { g.ox += (g.tox > g.ox ? 1 : -1) * (abs(g.tox - g.ox) > 3 ? 3 : 1); moving = true; }
        if (g.oy != g.toy) { g.oy += (g.toy > g.oy ? 1 : -1) * (abs(g.toy - g.oy) > 3 ? 3 : 1); moving = true; }
        if (g.blink == 1) { g.cur_h -= 18; if (g.cur_h <= 8) { g.cur_h = 8; g.blink = 2; } moving = true; }
        else if (g.blink == 2) { g.cur_h += 18; if (g.cur_h >= g.base_h) { g.cur_h = g.base_h; g.blink = 0; } moving = true; }
        else if (g.cur_h != g.base_h) { g.cur_h += (g.cur_h < g.base_h ? 8 : -8); if (abs(g.cur_h - g.base_h) < 8) g.cur_h = g.base_h; moving = true; }

        if (s_blink_en && g.autoblink && g.blink == 0 && --g.blink_t <= 0) { g.blink = 1; g.blink_t = 70 + rand() % 100; }
        if (s_idle_en && g.idle && --g.idle_t <= 0) { g.tox = (rand() % (2 * mv + 1)) - mv; g.toy = (rand() % (2 * mvy + 1)) - mvy; g.idle_t = 45 + rand() % 70; }

        /* 原版 RoboEyes 动作: laugh 上下弹 / confused 左右晃 / talk 说话轻晃 */
        static unsigned ph = 0; ph++;
        if (s_efx == 1) { g.oy = (int)(sinf(ph * 0.55f) * (EH / 8)); moving = true; if (--s_efx_frames <= 0) { s_efx = 0; g.oy = 0; } }
        else if (s_efx == 2) { g.ox = (int)(sinf(ph * 0.95f) * (EW / 6)); moving = true; if (--s_efx_frames <= 0) { s_efx = 0; g.ox = 0; } }
        else if (s_efx == 3) { g.oy = (int)(sinf(ph * 0.6f) * (EH / 14)); moving = true; }

        static int prev_mode = -1;
        if (s_mode != prev_mode) {     /* 切模式先刷一帧纯黑,清掉上一屏残影 */
            memset(s_fb, 0, (size_t)W * H * sizeof(uint16_t));
            push_fb();
            prev_mode = s_mode; g.dirty = true;
        }
        if (moving || g.dirty || s_efx) { render_and_push(); g.dirty = false; }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}

void face_init(void) {
    my_spi_init();
    spilcd_init();
    spilcd_clear(BG);
    W = spilcddev.width;
    H = spilcddev.height;
    ESP_LOGI("face", "LCD %dx%d", W, H);
    compute_geom(28);
    s_fb = heap_caps_malloc((size_t)W * H * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    s_bounce = heap_caps_malloc((size_t)W * BAND * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    g.mood = M_DEFAULT; g.base_h = EH; g.cur_h = EH;
    g.autoblink = true; g.idle = true; g.blink_t = 60; g.idle_t = 60;
    if (s_fb && s_bounce) xTaskCreatePinnedToCore(anim_task, "face", 4096, NULL, 4, NULL, 0);
    else ESP_LOGE("face", "缓冲分配失败");
}

/* ============ 开机状态日志(深色渐变 + 居中标题 + 透明彩色文字) ============ */
/* 复用 spilcd 字库(定义在 spilcd.o 里) */
extern const unsigned char asc2_1608[95][16];
extern const unsigned char asc2_2412[95][48];
extern const unsigned char asc2_3216[95][64];

static inline uint16_t sw(uint16_t c) { return (uint16_t)((c << 8) | (c >> 8)); }  /* 面板字节序 */
static inline uint16_t rgb565(int r, int g_, int b) { return (uint16_t)(((r & 0xF8) << 8) | ((g_ & 0xFC) << 3) | (b >> 3)); }
static inline void putpx(int x, int y, uint16_t cs) { if (x >= 0 && x < W && y >= 0 && y < H) s_fb[y * W + x] = cs; }

/* 把字符画进 s_fb(透明: 只点亮笔画像素)。size=16/24/32 */
static void draw_char_fb(int x, int y, char ch, int size, uint16_t cs) {
    if (ch < ' ' || ch > '~') return;
    const unsigned char *gph; int w, h;
    if (size == 32)      { gph = asc2_3216[ch - ' ']; w = 16; h = 32; }
    else if (size == 24) { gph = asc2_2412[ch - ' ']; w = 12; h = 24; }
    else                 { gph = asc2_1608[ch - ' ']; w = 8;  h = 16; }
    int bpr = (w + 7) / 8;
    for (int row = 0; row < h; row++)
        for (int col = 0; col < w; col++)
            if (gph[row * bpr + col / 8] & (0x80 >> (col % 8))) putpx(x + col, y + row, cs);
}
/* 解码一个 UTF-8 字符, 推进指针, 返回码点 */
static uint32_t utf8_next(const char **pp) {
    const unsigned char *s = (const unsigned char *)*pp;
    uint32_t cp;
    if (s[0] < 0x80) { cp = s[0]; *pp += 1; }
    else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F); *pp += 2; }
    else if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) { cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F); *pp += 3; }
    else { cp = s[0]; *pp += 1; }
    return cp;
}
/* 画 16x16 中文字模 */
static void draw_cjk16(int x, int y, const uint8_t *g, uint16_t cs) {
    for (int row = 0; row < 16; row++) {
        uint8_t b0 = g[row * 2], b1 = g[row * 2 + 1];
        for (int col = 0; col < 16; col++) {
            uint8_t bit = (col < 8) ? (b0 & (0x80 >> col)) : (b1 & (0x80 >> (col - 8)));
            if (bit) putpx(x + col, y + row, cs);
        }
    }
}
/* UTF-8 文本: ASCII 走点阵字(size/2 宽), 中文走 16x16 字库 */
static int text_w(const char *s, int size) {
    int w = 0;
    while (*s) { uint32_t cp = utf8_next(&s); w += (cp < 0x80) ? (size / 2) : 16; }
    return w;
}
static void draw_text_fb(int x, int y, const char *s, int size, uint16_t color) {
    uint16_t cs = sw(color);
    while (*s) {
        uint32_t cp = utf8_next(&s);
        if (cp < 0x80) { draw_char_fb(x, y, (char)cp, size, cs); x += size / 2; }
        else { const uint8_t *g = cjk_glyph(cp); if (g) draw_cjk16(x, y, g, cs); x += 16; }
    }
}


/* 矩形填充(颜色已字节交换) */
static void fillr(int x, int y, int w, int h, uint16_t cs) {
    for (int j = 0; j < h; j++) {
        int yy = y + j; if (yy < 0 || yy >= H) continue;
        uint16_t *p = s_fb + (size_t)yy * W;
        for (int i = 0; i < w; i++) { int xx = x + i; if (xx >= 0 && xx < W) p[xx] = cs; }
    }
}
/* 画一个时钟大数字('0'..'9' 或 ':'), cs 已交换 */
static void draw_bigdigit(int x, int y, char ch, uint16_t cs) {
    int idx;
    if (ch >= '0' && ch <= '9') idx = ch - '0';
    else if (ch == ':') idx = 10;
    else return;
    const uint8_t *gph = CLOCKFONT[idx];
    for (int row = 0; row < CF_H; row++)
        for (int col = 0; col < CF_W; col++)
            if (gph[row * CF_BPR + col / 8] & (0x80 >> (col % 8))) putpx(x + col, y + row, cs);
}

/* 大时钟(清晰数字, 可用自定义背景图) */
static void draw_clock_screen(void) {
    bool photo = (s_clockbg != NULL);
    if (photo) {
        memcpy(s_fb, s_clockbg, (size_t)W * H * sizeof(uint16_t));
    } else {
        for (int y = 0; y < H; y++) {        /* 渐变背景 */
            int t = y * 255 / (H - 1);
            uint16_t cs = sw(rgb565((10 * (255 - t) + 2 * t) / 255, (15 * (255 - t) + 5 * t) / 255, (34 * (255 - t) + 14 * t) / 255));
            uint16_t *p = s_fb + (size_t)y * W;
            for (int x = 0; x < W; x++) p[x] = cs;
        }
    }

    /* 顶部日期(带阴影,任何背景都清晰) */
    const char *dt = s_date[0] ? s_date : "deskpet";
    int dx = (W - text_w(dt, 16)) / 2;
    draw_text_fb(dx + 1, 15, dt, 16, 0x0000);
    draw_text_fb(dx, 14, dt, 16, rgb565(210, 235, 255));
    if (!photo) for (int x = 20; x < W - 20; x++) putpx(x, 40, sw(rgb565(50, 80, 130)));

    /* HH:MM 大数字(冒号每秒闪 + 阴影描边) */
    int hh = s_hh < 0 ? 0 : s_hh, mm = s_mm;
    char tm[16];
    snprintf(tm, sizeof(tm), "%02d%c%02d", hh, (s_ss % 2) ? ' ' : ':', mm);
    int gap = 4, total = 5 * CF_W + 4 * gap;
    int x0 = (W - total) / 2, y = 58;
    uint16_t on = sw(rgb565(0, 235, 255));
    for (int i = 0, x = x0; i < 5; i++, x += CF_W + gap) draw_bigdigit(x + 3, y + 3, tm[i], 0x0000); /* 阴影 */
    for (int i = 0, x = x0; i < 5; i++, x += CF_W + gap) draw_bigdigit(x, y, tm[i], on);            /* 时间 */

    /* 底部: 秒(无背景图时带进度条) */
    char sec[8]; snprintf(sec, sizeof(sec), "%02d", s_ss);
    if (!photo) {
        int bw = W - 80, bx = 40, by = 168;
        fillr(bx, by, bw, 6, sw(rgb565(30, 45, 70)));
        fillr(bx, by, bw * (s_ss % 60) / 59, 6, sw(rgb565(0, 200, 230)));
    }
    int sx = (W - text_w(sec, 16)) / 2;
    draw_text_fb(sx + 1, 187, sec, 16, 0x0000);
    draw_text_fb(sx, 186, sec, 16, rgb565(180, 210, 235));
    if (s_hh < 0) draw_text_fb((W - text_w("syncing...", 12)) / 2, 216, "syncing...", 12, rgb565(120, 140, 170));
}
void face_set_clockbg(const uint16_t *img) { s_clockbg = img; }
void face_set_talking(bool on) {
    if (on) { s_efx = 3; }
    else if (s_efx == 3) { s_efx = 0; g.oy = 0; }
    g.dirty = true;
}

/* 待办/提醒倒计时页 */
static void draw_agenda_screen(void) {
    for (int y = 0; y < H; y++) {            /* 渐变背景 */
        int t = y * 255 / (H - 1);
        uint16_t cs = sw(rgb565((12 * (255 - t) + 3 * t) / 255, (18 * (255 - t) + 6 * t) / 255, (40 * (255 - t) + 16 * t) / 255));
        uint16_t *p = s_fb + (size_t)y * W;
        for (int x = 0; x < W; x++) p[x] = cs;
    }
    const char *title = "待办 / 提醒";
    draw_text_fb((W - text_w(title, 16)) / 2, 8, title, 16, rgb565(120, 230, 255));
    for (int x = 16; x < W - 16; x++) putpx(x, 30, sw(rgb565(60, 90, 140)));

    char lines[6][64];
    int n = clock_get_agenda(lines, 6);
    if (n == 0) {
        const char *e = "暂无提醒";
        draw_text_fb((W - text_w(e, 16)) / 2, H / 2 - 8, e, 16, rgb565(150, 180, 215));
        s_agenda_sel = 0;
    } else {
        if (s_agenda_sel >= n) s_agenda_sel = n - 1;
        if (s_agenda_sel < 0) s_agenda_sel = 0;
        for (int i = 0; i < n; i++) {
            int y = 40 + i * 22;
            if (i == s_agenda_sel) {                 /* 选中行高亮 */
                fillr(8, y - 2, W - 16, 20, sw(rgb565(0, 120, 150)));
                draw_text_fb(14, y, lines[i], 16, rgb565(255, 255, 255));
            } else {
                draw_text_fb(14, y, lines[i], 16, rgb565(200, 215, 235));
            }
        }
        draw_text_fb(10, H - 18, "KEY2选择  KEY3删除", 14, rgb565(130, 160, 190));
    }
}

#define MAXL 11
static char s_lines[MAXL][40];
static uint8_t s_lvl[MAXL];
static int s_nl = 0;

/* 等级配色(真实RGB565) */
static uint16_t lvl_color(int lv) {
    if (lv == 1) return rgb565(90, 230, 160);   /* 薄荷绿=成功 */
    if (lv == 2) return rgb565(255, 110, 110);  /* 珊瑚红=错误 */
    return rgb565(200, 212, 230);               /* 浅灰蓝=普通 */
}

static void boot_redraw(void) {
    /* 1) 竖向渐变背景: 顶部深蓝 -> 底部近黑 */
    for (int y = 0; y < H; y++) {
        int t = y * 255 / (H - 1);
        uint16_t cs = sw(rgb565((14 * (255 - t) + 3 * t) / 255,
                                (22 * (255 - t) + 6 * t) / 255,
                                (46 * (255 - t) + 18 * t) / 255));
        uint16_t *p = s_fb + (size_t)y * W;
        for (int x = 0; x < W; x++) p[x] = cs;
    }
    /* 2) 标题居中 */
    const char *title = "DeskPet";
    draw_text_fb((W - text_w(title, 32)) / 2, 14, title, 32, rgb565(120, 230, 255));
    const char *sub = "booting up";
    draw_text_fb((W - text_w(sub, 16)) / 2, 50, sub, 16, rgb565(120, 150, 190));
    /* 3) 分隔线 */
    for (int x = 24; x < W - 24; x++) putpx(x, 72, sw(rgb565(60, 90, 140)));
    /* 4) 日志行: 小圆点(等级色) + 文本 */
    int y0 = 84, lh = 14;
    for (int i = 0; i < s_nl; i++) {
        int y = y0 + i * lh;
        uint16_t c = lvl_color(s_lvl[i]), cs = sw(c);
        for (int dy = 0; dy < 4; dy++) for (int dx = 0; dx < 4; dx++) putpx(20 + dx, y + 5 + dy, cs);
        draw_text_fb(30, y, s_lines[i], 12, c);
    }
    push_fb();
}

void face_boot_begin(void) {
    s_nl = 0;
    boot_redraw();
}
/* level: 0=普通 1=成功(绿) 2=错误(红) */
void face_boot_log(const char *msg, int level) {
    if (s_nl >= MAXL) {                       /* 满了就整体上滚一行 */
        for (int i = 1; i < MAXL; i++) { memcpy(s_lines[i - 1], s_lines[i], sizeof(s_lines[0])); s_lvl[i - 1] = s_lvl[i]; }
        s_nl = MAXL - 1;
    }
    strncpy(s_lines[s_nl], msg, sizeof(s_lines[0]) - 1);
    s_lines[s_nl][sizeof(s_lines[0]) - 1] = 0;
    s_lvl[s_nl] = (uint8_t)level;
    s_nl++;
    boot_redraw();
}
/* 结束开机日志，切到眼睛动画 */
void face_run(void) {
    g.dirty = true;
    s_running = true;
}

/* ---- 给配网界面用的通用绘制原语(传真实RGB565,内部转字节序) ---- */
int  face_w(void) { return W; }
int  face_h(void) { return H; }
void face_fb_fill(uint16_t color) {
    uint16_t cs = sw(color);
    for (size_t i = 0; i < (size_t)W * H; i++) s_fb[i] = cs;
}
void face_fb_rect(int x, int y, int w, int h, uint16_t color) {
    uint16_t cs = sw(color);
    for (int yy = y; yy < y + h; yy++)
        if (yy >= 0 && yy < H) { uint16_t *p = s_fb + (size_t)yy * W; for (int xx = x; xx < x + w; xx++) if (xx >= 0 && xx < W) p[xx] = cs; }
}
void face_fb_text(int x, int y, const char *s, int size, uint16_t color) { draw_text_fb(x, y, s, size, color); }
void face_set_time(int hh, int mm, int ss, const char *date) {
    static int pmm = -1, pss = -1;
    s_hh = hh; s_mm = mm; s_ss = ss;
    if (date) { strncpy(s_date, date, sizeof(s_date) - 1); s_date[sizeof(s_date) - 1] = 0; }
    bool changed = (s_mode != 0) ? (ss != pss) : (mm != pmm);  /* 时钟/待办按秒刷,眼睛按分 */
    if (changed) g.dirty = true;
    pmm = mm; pss = ss;
}
void face_set_mode(int mode) { s_mode = mode; if (mode == 2) s_agenda_sel = 0; g.dirty = true; }
int  face_get_mode(void) { return s_mode; }
void face_agenda_move(int delta) {
    int n = clock_count();
    if (n <= 0) { s_agenda_sel = 0; g.dirty = true; return; }
    s_agenda_sel = ((s_agenda_sel + delta) % n + n) % n;   /* 循环 */
    g.dirty = true;
}
int  face_agenda_sel(void) { return s_agenda_sel; }
void face_refresh(void) { g.dirty = true; }
void face_set_status(const char *s) {
    if (!s) s = "";
    if (strncmp(s_status, s, sizeof(s_status)) != 0) {
        strncpy(s_status, s, sizeof(s_status) - 1);
        s_status[sizeof(s_status) - 1] = 0;
        g.dirty = true;   /* 状态变了立即重画 */
    }
}
int  face_fb_text_w(const char *s, int size) { return text_w(s, size); }
void face_fb_push(void) { push_fb(); }

/* 由 SD 配置应用：颜色(原始RGB565)、眼宽%、自动眨眼、游移 */
void face_configure(uint16_t color_rgb565, int size_pct, bool blink, bool idle) {
    s_eye = (uint16_t)((color_rgb565 << 8) | (color_rgb565 >> 8));  /* 字节交换匹配面板 */
    s_blink_en = blink;
    s_idle_en = idle;
    compute_geom(size_pct);
    g.base_h = EH; g.cur_h = EH;
    g.dirty = true;
}

void face_show(face_t f) {
    switch (f) {
    case FACE_LISTEN: g.mood = M_DEFAULT; g.base_h = EH * 125 / 100; g.autoblink = false; g.idle = false; g.tox = g.toy = 0; s_efx = 0; break;
    case FACE_THINK:  g.mood = M_DEFAULT; g.base_h = EH; g.autoblink = false; g.idle = false; g.tox = EW / 6; g.toy = -EH / 6; s_efx = 0; break;
    case FACE_SPEAK:  g.mood = M_DEFAULT; g.base_h = EH; g.autoblink = true;  g.idle = false; g.tox = g.toy = 0; s_efx = 0; break;
    /* 开心: happy 心情 + laugh 上下弹跳(原版动作) */
    case FACE_LOVE:
    case FACE_HAPPY:  g.mood = M_HAPPY;   g.base_h = EH; g.autoblink = true;  g.idle = false; g.tox = g.toy = 0; s_efx = 1; s_efx_frames = 42; break;
    case FACE_CRY:
    case FACE_SAD:    g.mood = M_TIRED;   g.base_h = EH * 70 / 100; g.autoblink = false; g.idle = false; g.tox = 0; g.toy = EH / 8; s_efx = 0; break;
    case FACE_ANGRY:  g.mood = M_ANGRY;   g.base_h = EH; g.autoblink = false; g.idle = false; g.tox = 0; g.toy = 0; s_efx = 0; break;
    /* 惊讶: 睁大 + confused 左右晃(原版动作) */
    case FACE_SURPRISE: g.mood = M_DEFAULT; g.base_h = EH * 140 / 100; g.autoblink = false; g.idle = false; g.toy = 0; s_efx = 2; s_efx_frames = 30; break;
    case FACE_SLEEP:  g.mood = M_SLEEP; g.autoblink = false; g.idle = false; g.tox = 0; g.toy = 0; s_efx = 0; break;
    case FACE_IDLE:
    default:          g.mood = M_DEFAULT; g.base_h = EH; g.autoblink = true; g.idle = true; s_efx = 0; break;
    }
    g.dirty = true;
}
