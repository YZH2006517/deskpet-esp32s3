/**
 * @file wake.h
 * @brief 离线唤醒词(esp-sr WakeNet, "你好小智")。持续喂麦克风音频做检测。
 */
#ifndef __WAKE_H__
#define __WAKE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int  wake_init(void);          /* 初始化 AFE+WakeNet(读 model 分区)。0=成功 */
bool wake_listen_step(void);   /* 读一小段麦克风喂检测，返回 true=检测到唤醒词 */
void wake_reset(void);         /* 对话后清空 AFE 缓冲，重新开始听 */
int  wake_capture(uint8_t **out_pcm, size_t *out_len, int max_ms); /* VAD 动态收音 */
void wake_set_vad(int trail_ms, int giveup_ms);                    /* 配置 VAD 时长 */
void wake_set_word(const char *keyword);                           /* 选唤醒词模型(如 nihaoxiaozhi) */

#endif
