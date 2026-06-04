/**
 * @file mem.h
 * @brief 多轮对话记忆，持久化到 SD 卡 /0:/memory.json（跨重启不忘）。
 */
#ifndef __MEM_H__
#define __MEM_H__

#include "cJSON.h"

void mem_set_max(int msgs);                           /* 设置最多保留多少条消息(轮数*2) */
void mem_load(void);                                  /* 开机从 SD 载入历史 */
cJSON *mem_array(void);                               /* 历史消息数组(只读引用) */
void mem_add(const char *role, const char *content);  /* 追加一条并存盘(自动裁剪) */

#endif
