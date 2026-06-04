# DeskPet 桌宠（ESP32-S3 独立运行）

一个跑在 **正点原子 DNESP32S3** 开发板上的语音桌宠：板子直接联网调用火山引擎（语音识别 / 语音合成）和豆包大模型，**不需要电脑**。带离线唤醒词、多轮记忆、RoboEyes 动画表情、数字时钟 / 待办倒计时、闹钟提醒、体感互动、接近感应自动睡眠，全部参数可用配套 PC 工具图形化配置。

> 配置（WiFi / 密钥 / 音色 / 性格…）都存在 **SD 卡的 `deskpet.json`** 里，仓库不含任何密钥；克隆下来填上自己的 key 即可用。

## 硬件
- 正点原子 DNESP32S3（ESP32-S3 + 8MB PSRAM + 16MB Flash）
- 板载 1.3" SPI ST7789 屏、ES8388 + 麦克风 + 喇叭、SD 卡槽、XL9555 扩展 IO（KEY0~3 按键 / 蜂鸣器 / 背光）、QMA6100P 加速度计、AP3216C 光感接近

## 目录结构
```
firmware/        ESP-IDF 工程(C 固件)
  main/          应用代码 + idf_component.yml + clockfont.h
  components/BSP/ 正点原子板级驱动
  assets/cjkfont.bin   中文点阵字库(烧到 0x810000)
  sd_card/deskpet.example.json  配置模板(复制成 deskpet.json 填写)
  tools/         字库生成脚本(开发用, 普通用户不需要)
  partitions-16MiB.csv  分区表
  flash_all.ps1  一键烧录脚本
configurator/    PC 图形配置器(改 SD 上的 deskpet.json + 时钟背景图)
  deskpet_config.exe   打包好的程序(Windows 双击即用)
  deskpet_config.py    源码
```

## 一、申请 API 与开通模型（全部用火山引擎账号）

桌宠用到 **3 个云端能力**，都在 [火山引擎 volcengine.com](https://www.volcengine.com) 一个账号下开通（需实名认证）：① 豆包大模型（对话）② 大模型语音识别（听）③ 大模型语音合成（说）。

### A. 豆包大模型 —— 对话大脑（火山方舟 Ark）
控制台：**火山方舟（ark.console.volcengine.com）**
1. 开通 **Doubao（豆包）大模型**，例如 `Doubao-Seed-1.6`、`Doubao-1.5-pro/lite` 等任选其一（轻量版便宜够用）。
2. 在「API Key 管理」创建一个 **API Key** → 形如 `ark-xxxxxxxx-xxxx-...` → 填配置里的 **`ark_key`**。
3. 在「在线推理 / 接入点(Endpoint)」创建一个接入点并绑定上面那个豆包模型 → 得到接入点 ID **`ep-xxxxxxxx`** → 填 **`llm_endpoint`**。
> 固件调用 `https://ark.cn-beijing.volces.com/api/v3/chat/completions`。

### B. 大模型语音识别 ASR + C. 大模型语音合成 TTS —— 听和说（火山语音技术）
控制台：**语音技术（console.volcengine.com/speech）**
1. 创建一个**应用**，记下应用的 **App ID** 和 **Access Token**（这俩 ASR/TTS 共用）→ 填 **`volc_app`** 和 **`volc_token`**。
2. 在这个应用里开通两个服务：
   - **流式语音识别（大模型）** —— 把你说的话转成文字。
   - **语音合成（大模型 TTS）** —— 桌宠开口说话；并在「音色管理」里**开通你想用的音色**：
     - **1.0 音色**（如 湾湾小何 `zh_female_wanwanxiaohe_moon_bigtts`）→ 资源 ID `volc.service_type.10029`
     - **2.0 / 角色音色**（`*_uranus_bigtts` / `saturn_*`）→ 资源 ID `seed-tts-2.0`，需另购「语音合成2.0字符版」
> 固件调用 `wss://openspeech.bytedance.com`（ASR 用 sauc 大模型，TTS 用 v3 双向流式）。

### 字段对照（填进 deskpet.json）
| 字段 | 来自哪里 | 示例/说明 |
|------|----------|-----------|
| `ark_key` | 火山方舟 → API Key | `ark-xxxx...` |
| `llm_endpoint` | 火山方舟 → 推理接入点 | `ep-xxxxxxxx` |
| `volc_app` | 语音技术 → 应用 App ID | 一串数字 |
| `volc_token` | 语音技术 → 应用 Access Token | |
| `speaker` | TTS 音色名 | 配置器下拉里选，~120 个 |
| `tts_resource` | TTS 资源 ID | 1.0→`volc.service_type.10029`；2.0→`seed-tts-2.0`（配置器自动填） |

> 没声音/没识别多半是：对应服务没开通、音色没买、或 `tts_resource` 与音色版本不匹配。各服务都有免费额度，个人玩够用。

## 二、准备 SD 卡配置
1. 把 `firmware/sd_card/deskpet.example.json` 复制为 **`deskpet.json`** 放到 SD 卡根目录。
2. 用上面申请到的值填 `wifi_ssid`/`wifi_pass`、`ark_key`/`llm_endpoint`、`volc_app`/`volc_token`、`speaker`/`tts_resource`。
3. 或者直接用 **配置器**（见下）图形化填写，免手写 JSON。

## 三、编译 & 烧录固件
需要 **ESP-IDF v5.3.x**（含 esp-sr 离线语音）。在 ESP-IDF 终端：
```bash
cd firmware
idf.py set-target esp32s3
idf.py build
# 一键烧录(app + 唤醒词模型 + 中文字库):
./flash_all.ps1 -Port COM5        # Windows PowerShell
# 或手动:
#   idf.py -p COM5 flash
#   python -m esptool --chip esp32s3 -p COM5 write_flash 0x810000 assets/cjkfont.bin
```
分区：app `0x10000`，唤醒词模型 `model` `0x410000`，中文字库 `cjkfont` `0x810000`。

首次 `idf.py build` 会自动下载 `esp_websocket_client`、`esp-sr` 等依赖。

## 四、PC 配置器（可选，推荐）
`configurator/deskpet_config.exe` 双击运行（Windows）：
- 自动找到 SD 卡上的 `deskpet.json`，图形化改 WiFi / 密钥 / 音色 / 性格 / 音量 / 唤醒词 / 眼睛颜色 等**全部参数**。
- 可选一张图片作**时钟页背景**（自动转好写入 SD）。
- 改完保存 → SD 插回开发板 → 按 RST 生效。

自行打包：`cd configurator && build.bat`（需 Python + `pip install -r requirements.txt`）。

## 五、使用
- 说唤醒词（默认“你好小智”）或按 BOOT → 说话 → 桌宠语音回复，表情随情绪变化。
- **KEY1 单击**：大数字时钟页 ⇄ 眼睛；**双击**：待办 / 提醒倒计时页。
- 语音“X 分钟后提醒我…”“每天几点提醒我…”设提醒（存 SD，断电不丢）。
- 敲桌子 / 拿起来 → 体感反应；没人且静置约 90 秒自动睡眠熄屏，靠近 / 出声唤醒。

## 火山音色资源 ID 说明
1.0 音色（`*_moon_bigtts`）用 `volc.service_type.10029`；2.0 音色（`*_uranus_bigtts`）/ 角色音色（`saturn_*`）用 `seed-tts-2.0`，且需在火山控制台开通对应计费商品。配置器选音色时会自动填对应资源 ID。

## 许可
个人 DIY 项目，按需自取。板级驱动版权归正点原子；中文字库由系统字体生成，仅供学习。
