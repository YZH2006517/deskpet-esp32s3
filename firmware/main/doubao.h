/**
 * @file doubao.h
 * @brief 板子直连豆包大模型 (火山方舟 ark, HTTPS)。输入文字→回复文字。
 */
#ifndef __DOUBAO_H__
#define __DOUBAO_H__

#include <stddef.h>

/**
 * 调豆包 LLM 对话（单轮 + 人格）。
 * @param user_text 用户说的话
 * @param persona   人格(可空, 空则用默认)
 * @param ark_key   豆包 ARK API Key
 * @param endpoint  LLM endpoint (ep-...)
 * @param out       回复输出
 * @return 0 成功
 */
int doubao_chat(const char *user_text, const char *persona, const char *reply_style,
                const char *ark_key, const char *endpoint, char *out, size_t out_size);

#endif
