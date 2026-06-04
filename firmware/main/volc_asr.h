/**
 * @file volc_asr.h
 * @brief 板子直连火山大模型流式语音识别(sauc bigmodel)。
 *        录音(麦克风) → wss 上传 → 返回识别文字。协议移植自 volc_asr.ts。
 */
#ifndef __VOLC_ASR_H__
#define __VOLC_ASR_H__

#include <stddef.h>
#include <stdint.h>

/**
 * 录音约 4 秒并识别，结果写入 out_text。
 * @return 0 成功(out_text 为识别文字)；非 0 失败
 */
int volc_asr_recognize(char *out_text, size_t out_size,
                       const char *app_key, const char *access_key, int sample_rate);

/** 用已收好的 PCM(16k单声道)识别(配合 wake_capture 的 VAD 动态收音) */
int volc_asr_recognize_pcm(char *out_text, size_t out_size,
                           const char *app_key, const char *access_key, int sample_rate,
                           const uint8_t *pcm, size_t pcm_len);

#endif
