@echo off
REM 把配置器打包成单文件 exe (需要 Python + pip install -r requirements.txt)
cd /d "%~dp0"
pip install -r requirements.txt
python -m PyInstaller --noconfirm --onefile --windowed --name deskpet_config deskpet_config.py
echo.
echo 生成完成: dist\deskpet_config.exe
pause
