# DeskPet 一键烧录 (在 ESP-IDF 终端里, firmware 目录下运行)
# 用法:  .\flash_all.ps1 -Port COM5
param([string]$Port = "COM5")

Write-Host "==> 编译并烧录 bootloader / 分区表 / app / 唤醒词模型 ..."
idf.py -p $Port flash
if ($LASTEXITCODE -ne 0) { Write-Host "idf.py flash 失败"; exit 1 }

Write-Host "==> 烧录中文字库 cjkfont.bin -> 0x810000 ..."
python -m esptool --chip esp32s3 -p $Port write_flash 0x810000 assets/cjkfont.bin

Write-Host "==> 完成。若唤醒词无效, 手动烧模型:"
Write-Host "    python -m esptool --chip esp32s3 -p $Port write_flash 0x410000 build/srmodels/srmodels.bin"
