@echo off
set PATH=D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts
D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts\python.exe G:\ESP\esp-idf\components\esptool_py\esptool\esptool.py --chip esp32 -p COM10 -b 115200 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_freq 40m --flash_size 4MB 0x10000 g:\ESP\xueersi-xiaomiao-main\esp-idf\build\xiaomiao.bin > g:\ESP\xueersi-xiaomiao-main\esp-idf\flash_log.txt 2>&1
echo FLASH_EXIT=%ERRORLEVEL%>> g:\ESP\xueersi-xiaomiao-main\esp-idf\flash_log.txt
