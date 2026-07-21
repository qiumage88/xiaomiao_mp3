@echo off
set PATH=D:\Users\Administrator\.espressif\python_env\idf5.2_py3.8_env\Scripts;D:\Users\Administrator\.espressif\tools\cmake\3.24.0\bin;D:\Users\Administrator\.espressif\tools\ninja\1.11.1;D:\Users\Administrator\.espressif\tools\xtensa-esp-elf\esp-13.2.0_20230928\xtensa-esp-elf\bin;D:\Users\Administrator\.espressif\tools\ccache\4.8\ccache-4.8-windows-x86_64
set IDF_PATH=G:\ESP\esp-idf
set CCACHE_DISABLE=1
cd /d g:\ESP\xueersi-xiaomiao-main\esp-idf\build
ninja > g:\ESP\xueersi-xiaomiao-main\esp-idf\build_log.txt 2>&1
echo BUILD_EXIT=%ERRORLEVEL%>> g:\ESP\xueersi-xiaomiao-main\esp-idf\build_log.txt
