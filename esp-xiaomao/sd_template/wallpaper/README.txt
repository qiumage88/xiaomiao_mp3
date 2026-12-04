壁纸放到本机 SD 卡目录： /sdcard/wallpaper/

格式要求（设备直接读取，不要放 jpg/png）：
  - 160 x 128
  - RGB565 小端，裸像素
  - 扩展名 .bin
  - 文件大小固定 40960 字节（160*128*2）

从工程 img/img_wallpaper 转换：
  cd esp-xiaomao
  python tools/wallpaper_to_sd.py

生成的 .bin 在 sd_template/wallpaper/，复制到卡里 wallpaper/ 即可。

生效 / 切换：
  1) 把 .bin 拷到卡上 wallpaper/ 目录
  2) 设备上打开「文件」→ 进入 wallpaper/ → 选中某个 .bin 按 B
     成功会提示「已设为壁纸」，当前页背景立即切换并记住
  3) 未手动选过时：自动用 wallpaper/ 下按名字排序的第一个 .bin
  4) 都没有 → 用固件内置默认壁纸

注意：jpg/bmp 放在 img_wallpaper 只是电脑端素材，不会自动进卡。
