/**
 * @file motion.h
 * @brief QMA6100P 三轴加速度计：检测敲击/摇晃/拿起，触发表情反应。
 */
#ifndef __MOTION_H__
#define __MOTION_H__

#include <stdbool.h>

void motion_init(void);          /* 初始化 QMA + 启动检测任务(找不到芯片则静默跳过) */
void motion_set_busy(bool busy); /* 对话进行中置 true，体感反应暂停以免抢表情 */

#endif
