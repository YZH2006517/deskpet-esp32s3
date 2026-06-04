/**
 * @file clock.h
 * @brief NTP 对时 + 待机时间显示 + 提醒/闹钟调度。
 */
#ifndef __CLOCK_H__
#define __CLOCK_H__

#include <stdbool.h>
#include <stddef.h>

void clock_start(void);     /* 启动 SNTP 对时 + 1Hz 任务(刷新屏上时间/检查提醒) */
bool clock_synced(void);    /* 是否已对上时间 */

/* 加一条提醒。rel_sec>0: 相对现在多少秒后；否则按 hh:mm 每天定时。返回0成功 */
int  clock_add_reminder(int rel_sec, int hh, int mm, const char *msg);

/* 取出一条到期提醒(主循环空闲时轮询);有则填 msg 返回 true */
bool clock_take_due(char *msg, size_t n);

/* 填充待办列表(中文内容+倒计时/定时),返回条数。out 每行 64 字节 */
int  clock_get_agenda(char out[][64], int max);

int  clock_count(void);            /* 当前激活提醒条数 */
int  clock_delete_index(int n);    /* 删除按显示顺序第 n 条(0基)。0=成功 */

#endif
