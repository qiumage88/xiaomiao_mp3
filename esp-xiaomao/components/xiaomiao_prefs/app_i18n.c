#include "app_i18n.h"

#include "app_prefs.h"

static const char *pick(const char *zh, const char *en)
{
    return app_prefs_get_lang() == APP_LANG_EN ? en : zh;
}

const char *i18n_home_title(void) { return pick("小喵掌机", "XiaoMiao"); }
const char *i18n_menu_hint(void) { return pick("B 菜单", "B Menu"); }
const char *i18n_menu_title(void) { return pick("主菜单", "Menu"); }
const char *i18n_menu_music(void) { return pick("音乐", "Music"); }
const char *i18n_menu_settings(void) { return pick("设置", "Settings"); }
const char *i18n_menu_sensors(void) { return pick("传感器", "Sensors"); }
const char *i18n_menu_about(void) { return pick("关于", "About"); }
const char *i18n_menu_ebook(void) { return pick("电子书", "Ebook"); }
const char *i18n_menu_files(void) { return pick("文件", "Files"); }
const char *i18n_ebook_title(void) { return pick("电子书", "Ebook"); }
const char *i18n_ebook_empty(void) {
    return pick("无书籍\n请将 .txt 放入\n/sdcard/book", "No books\nPut .txt in\n/sdcard/book");
}
const char *i18n_ebook_settings(void) { return pick("电子书设置", "Ebook Settings"); }
const char *i18n_ebook_encoding(void) { return pick("编码", "Encoding"); }
const char *i18n_ebook_add_bookmark(void) { return pick("添加书签", "Add bookmark"); }
const char *i18n_ebook_goto_bookmark(void) { return pick("跳转书签", "Go bookmark"); }
const char *i18n_ebook_clear_bookmark(void) { return pick("清除书签", "Clear bookmark"); }
const char *i18n_ebook_bm_ok(void) { return pick("书签已保存", "Bookmark saved"); }
const char *i18n_ebook_bm_none(void) { return pick("无书签", "No bookmark"); }
const char *i18n_ebook_bm_cleared(void) { return pick("书签已清除", "Bookmark cleared"); }
const char *i18n_ebook_scan_ch(void) { return pick("扫描章节", "Scan chapters"); }
const char *i18n_ebook_open_ch(void) { return pick("章节列表", "Chapter list"); }
const char *i18n_ebook_ch_title(void) { return pick("章节", "Chapters"); }
const char *i18n_ebook_ch_empty(void) { return pick("无章节\n请先扫描", "No chapters\nScan first"); }
const char *i18n_ebook_ch_scanning(void) { return pick("扫描中…", "Scanning…"); }
const char *i18n_ebook_ch_done(void) { return pick("扫描完成", "Scan done"); }
const char *i18n_ebook_ch_fail(void) { return pick("未找到章节", "No chapters found"); }
const char *i18n_ebook_ch_none(void) { return pick("未扫描章节", "No chapter TOC"); }
const char *i18n_ebook_ch_hint(void) {
    return pick("UP/DN B跳转 A返回", "UP/DN B Jump A Back");
}
const char *i18n_ebook_read_hint(void) {
    return pick("UP/DN翻页 B设置 A返回", "UP/DN page B Set A Back");
}
const char *i18n_ebook_set_hint(void) {
    return pick("B确认 A返回", "B OK A Back");
}
const char *i18n_ebook_tts(void) { return pick("连续朗读", "Read continuously"); }
const char *i18n_ebook_tts_stop(void) { return pick("停止朗读", "Stop reading"); }
const char *i18n_ebook_tts_busy(void) { return pick("朗读中…自动翻页", "Reading…auto-page"); }
const char *i18n_ebook_tts_fail(void) { return pick("朗读失败", "TTS failed"); }
const char *i18n_files_title(void) { return pick("文件", "Files"); }
const char *i18n_files_empty(void) { return pick("空目录", "Empty folder"); }
const char *i18n_files_hint(void) {
    return pick("UP/DN B打开 A上级", "UP/DN B Open A Up");
}
const char *i18n_settings_title(void) { return pick("设置", "Settings"); }
const char *i18n_set_display(void) { return pick("显示设置", "Display"); }
const char *i18n_set_language(void) { return pick("语言选择", "Language"); }
const char *i18n_set_time(void) { return pick("时间设置", "Time"); }
const char *i18n_set_theme(void) { return pick("主题选择", "Theme"); }
const char *i18n_set_idle_blank(void) { return pick("背光息屏", "Auto Off"); }
const char *i18n_set_idle_time(void) { return pick("息屏时间", "Off Timer"); }
const char *i18n_set_brightness(void) { return pick("背光亮度", "Brightness"); }
const char *i18n_set_key_lock(void) { return pick("自动锁屏", "Auto Lock"); }
const char *i18n_key_lock_hint(void) {
    return pick("长按A键退出锁屏", "Hold A to unlock");
}
const char *i18n_key_lock_off(void) { return pick("关", "Off"); }
const char *i18n_set_bluetooth(void) { return pick("蓝牙", "Bluetooth"); }
const char *i18n_bt_title(void) { return pick("蓝牙设置", "Bluetooth"); }
const char *i18n_bt_connected(void) { return pick("已连接", "Connected"); }
const char *i18n_bt_not_connected(void) { return pick("未连接", "Not connected"); }
const char *i18n_bt_scan(void) { return pick("搜索设备", "Scan devices"); }
const char *i18n_on(void) { return pick("开", "On"); }
const char *i18n_off(void) { return pick("关", "Off"); }
const char *i18n_dlg_hint(void) {
    return pick("L/R调节  B/A退出", "L/R adjust  B/A exit");
}
const char *i18n_sensors_title(void) { return pick("传感器", "Sensors"); }
const char *i18n_temp(void) { return pick("温度", "Temp"); }
const char *i18n_humidity(void) { return pick("湿度", "Humidity"); }
const char *i18n_light(void) { return pick("光照", "Light"); }
const char *i18n_humidity_na(void) { return pick("无传感器", "N/A"); }
const char *i18n_about_title(void) { return pick("关于", "About"); }
const char *i18n_version(void) { return pick("软件版本", "Version"); }
const char *i18n_build_time(void) { return pick("编译时间", "Build"); }
const char *i18n_author(void) { return pick("作者", "Author"); }
const char *i18n_nav_hint(void) { return pick("UP/DN B确定 A返回", "UP/DN B OK A Back"); }
const char *i18n_no_sd_card(void) { return pick("未检测到内存卡", "No SD card"); }
