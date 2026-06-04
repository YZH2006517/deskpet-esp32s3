/**
 * @file cjkfont.h
 * @brief 16x16 中文点阵字库(存于 cjkfont 分区, U+3000..U+9FFF)。
 */
#ifndef __CJKFONT_H__
#define __CJKFONT_H__

#include <stdint.h>
#include <stdbool.h>

bool cjk_init(void);                    /* mmap 字库分区, 成功返回 true */
const uint8_t *cjk_glyph(uint32_t cp);  /* 取某字的 32 字节字模(16x16); 无则 NULL */

#endif
