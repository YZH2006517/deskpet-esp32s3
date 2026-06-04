/**
 * @file face.h
 * @brief 豆豆表情系统：在 ST7789 LCD 上画随状态变化的脸。
 */
#ifndef __FACE_H__
#define __FACE_H__

typedef enum {
    FACE_IDLE,     /* 待机 */
    FACE_LISTEN,   /* 聆听(录音) */
    FACE_THINK,    /* 思考 */
    FACE_SPEAK,    /* 说话 */
    FACE_HAPPY,    /* 开心 */
    FACE_SAD,      /* 难过 */
    FACE_ANGRY,    /* 生气 */
    FACE_SURPRISE, /* 惊讶 */
    FACE_LOVE,     /* 爱心眼 */
    FACE_CRY,      /* 哭 */
    FACE_SLEEP,    /* 睡觉(闭眼+Zzz) */
} face_t;

#include <stdbool.h>
#include <stdint.h>
void face_init(void);          /* 初始化 LCD(含 SPI/电源) */
void face_show(face_t f);      /* 显示某个表情 */
void face_configure(uint16_t color_rgb565, int size_pct, bool blink, bool idle); /* 应用 SD 配置 */

/* 开机状态日志：屏幕白底显示文字(此期间眼睛暂停)，就绪后调 face_run() 切到眼睛 */
void face_boot_begin(void);                  /* 清屏，开始记日志 */
void face_boot_log(const char *msg, int level); /* 加一行(level:0黑/1绿/2红) */
void face_run(void);                         /* 结束日志，启动眼睛动画 */

/* 通用帧缓冲绘制(配网界面等复用;颜色传真实RGB565) */
int  face_w(void);
int  face_h(void);
void face_fb_fill(uint16_t color);
void face_fb_rect(int x, int y, int w, int h, uint16_t color);
void face_fb_text(int x, int y, const char *s, int size, uint16_t color);
int  face_fb_text_w(const char *s, int size);
void face_fb_push(void);
void face_set_time(int hh, int mm, int ss, const char *date); /* 更新时间(角标/大表盘共用) */
void face_set_mode(int mode);                /* 0=眼睛 1=大时钟 2=待办/提醒倒计时 */
int  face_get_mode(void);
void face_agenda_move(int delta);            /* 待办页移动选中项(0=仅夹紧重画) */
int  face_agenda_sel(void);                  /* 当前选中的待办序号 */
void face_refresh(void);                     /* 强制重画一帧 */
void face_set_status(const char *s);         /* 左上角状态栏文字(空串=隐藏) */
void face_set_clockbg(const uint16_t *img);   /* 时钟页背景图(320x240 RGB565,已字节交换;NULL=渐变) */
void face_set_talking(bool on);               /* 说话时开嘴巴动画 */

#endif
