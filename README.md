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

## 一、准备 SD 卡配置
1. 把 `firmware/sd_card/deskpet.example.json` 复制为 **`deskpet.json`** 放到 SD 卡根目录。
2. 填入你自己的：
   - `wifi_ssid` / `wifi_pass`
   - `ark_key` / `llm_endpoint`（火山方舟 / 豆包）
   - `volc_app` / `volc_token`（火山语音）
3. 或者直接用 **配置器**（见下）图形化填写。

## 二、编译 & 烧录固件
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

## 三、PC 配置器（可选，推荐）
`configurator/deskpet_config.exe` 双击运行（Windows）：
- 自动找到 SD 卡上的 `deskpet.json`，图形化改 WiFi / 密钥 / 音色 / 性格 / 音量 / 唤醒词 / 眼睛颜色 等**全部参数**。
- 可选一张图片作**时钟页背景**（自动转好写入 SD）。
- 改完保存 → SD 插回开发板 → 按 RST 生效。

自行打包：`cd configurator && build.bat`（需 Python + `pip install -r requirements.txt`）。

## 四、使用
- 说唤醒词（默认“你好小智”）或按 BOOT → 说话 → 桌宠语音回复，表情随情绪变化。
- **KEY1 单击**：大数字时钟页 ⇄ 眼睛；**双击**：待办 / 提醒倒计时页。
- 语音“X 分钟后提醒我…”“每天几点提醒我…”设提醒（存 SD，断电不丢）。
- 敲桌子 / 拿起来 → 体感反应；没人且静置约 90 秒自动睡眠熄屏，靠近 / 出声唤醒。

## 火山音色资源 ID 说明
1.0 音色（`*_moon_bigtts`）用 `volc.service_type.10029`；2.0 音色（`*_uranus_bigtts`）/ 角色音色（`saturn_*`）用 `seed-tts-2.0`，且需在火山控制台开通对应计费商品。配置器选音色时会自动填对应资源 ID。

## 许可
个人 DIY 项目，按需自取。板级驱动版权归正点原子；中文字库由系统字体生成，仅供学习。
