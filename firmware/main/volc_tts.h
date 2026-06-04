/**
 * @file volc_tts.h
 * @brief 板子直连火山大模型 TTS（wss v3 双向流式），合成并从喇叭播放。
 *        协议移植自 PC 版 volc_tts.ts。
 */
#ifndef __VOLC_TTS_H__
#define __VOLC_TTS_H__

/**
 * 合成 text 并通过 I2S 喇叭播放（阻塞直到播完或超时）。
 * @param text       要说的话
 * @param app_key    火山 App ID (X-Api-App-Key)
 * @param access_key 火山 Access Token (X-Api-Access-Key)
 * @param speaker    音色
 * @param sample_rate 采样率(需与 I2S 一致, 如 24000)
 * @param resource_id X-Api-Resource-Id(NULL=默认 volc.service_type.10029)
 * @return 0 成功；非 0 失败
 */
int volc_tts_say(const char *text, const char *app_key, const char *access_key,
                 const char *speaker, int sample_rate, const char *resource_id);

#endif
