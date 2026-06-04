/**
 * @file ui_setup.h
 * @brief 板载配网界面：用 KEY0~3(上下左右)+BOOT(确定) 在屏幕软键盘上输入 WiFi。
 *        保存回 SD 的 deskpet.json。需在 face 处于"非眼睛"阶段调用(开机日志期)。
 */
#ifndef __UI_SETUP_H__
#define __UI_SETUP_H__

#include "cfg.h"

/* 进入配网界面，编辑 cfg 的 wifi_ssid/wifi_pass 并写回 SD。完成返回。 */
void ui_setup_run(deskpet_cfg_t *cfg);

#endif
