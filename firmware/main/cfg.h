/**
 * @file cfg.h
 * @brief 从 SD 卡 /0:/deskpet.json 读取全部可调配置。
 */
#ifndef __CFG_H__
#define __CFG_H__

#include <stdbool.h>

typedef struct {
    /* 网络 / 密钥 */
    char wifi_ssid[64];
    char wifi_pass[64];
    char ark_key[128];
    char llm_endpoint[64];
    char volc_app[32];
    char volc_token[80];
    char pc_agent[96];         /* 电脑控制助手地址,如 http://192.168.5.100:8765 (空=关) */
    /* 对话 */
    char pet_name[32];         /* 桌宠自称的名字 */
    char speaker[64];          /* TTS 音色 */
    char tts_resource[48];     /* TTS X-Api-Resource-Id(不同音色家族不同) */
    char persona[512];         /* 人格 */
    char reply_style[256];     /* 回复风格(拼在人格后) */
    int  mem_rounds;           /* 记忆轮数(每轮=一问一答) */
    int  sample_rate;          /* 音频采样率(唤醒需16000) */
    /* 音频 */
    int  spk_vol;              /* 喇叭音量 0~33 */
    int  mic_gain;             /* 麦克风增益 0~8 */
    /* 唤醒 / VAD */
    bool wake_enable;          /* 是否启用唤醒词 */
    char wake_word[32];        /* 唤醒词模型关键词(如 nihaoxiaozhi) */
    int  vad_trail_ms;         /* 说完停顿多久结束 */
    int  vad_max_ms;           /* 最长录音 */
    int  vad_giveup_ms;        /* 没说话放弃 */
    /* 表情 */
    char eye_color[8];         /* RGB565 十六进制, 如 "07FF" */
    int  eye_size_pct;         /* 眼宽占屏宽百分比 */
    bool eye_blink;            /* 自动眨眼 */
    bool eye_idle;             /* idle 游移 */
} deskpet_cfg_t;

/** 挂载 SD 并读取配置。0=成功 */
int cfg_load_from_sd(deskpet_cfg_t *cfg);

/** 把当前配置写回 SD 的 deskpet.json(全字段)。0=成功 */
int cfg_save_to_sd(const deskpet_cfg_t *cfg);

#endif
