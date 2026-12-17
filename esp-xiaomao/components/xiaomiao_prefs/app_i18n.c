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
const char *i18n_menu_daily_cut(void) { return pick("每日一斩", "Daily Cut"); }
const char *i18n_menu_vocab(void) { return pick("单词斩", "Vocab"); }
const char *i18n_menu_idiom(void) { return pick("成语斩", "Idiom"); }
const char *i18n_menu_poem(void) { return pick("诗词斩", "Poem"); }
const char *i18n_menu_midi(void) { return pick("MIDI", "MIDI"); }
const char *i18n_menu_pet(void) { return pick("宠物", "Pet"); }
const char *i18n_pet_title(void) { return pick("宠物养成", "Pet Care"); }
const char *i18n_pet_name(void) { return pick("鲸酱", "Kujira"); }
const char *i18n_pet_hunger(void) { return pick("饱食", "Food"); }
const char *i18n_pet_mood(void) { return pick("心情", "Mood"); }
const char *i18n_pet_clean(void) { return pick("清洁", "Clean"); }
const char *i18n_pet_health(void) { return pick("健康", "Health"); }
const char *i18n_pet_energy(void) { return pick("精力", "Energy"); }
const char *i18n_pet_stamina(void) { return pick("体力", "Stamina"); }
const char *i18n_pet_money(void) { return pick("金币", "Coins"); }
const char *i18n_pet_age(void) { return pick("年龄", "Age"); }
const char *i18n_pet_hour_unit(void) { return pick("小时", "h"); }
const char *i18n_pet_day_unit(void) { return pick("天", "d"); }
const char *i18n_pet_stage_egg(void) { return pick("蛋", "Egg"); }
const char *i18n_pet_stage_baby(void) { return pick("幼崽", "Baby"); }
const char *i18n_pet_stage_child(void) { return pick("少年", "Kid"); }
const char *i18n_pet_stage_teen(void) { return pick("青年", "Teen"); }
const char *i18n_pet_stage_adult(void) { return pick("成年", "Adult"); }
const char *i18n_pet_act_feed(void) { return pick("喂食", "Feed"); }
const char *i18n_pet_act_play(void) { return pick("玩耍", "Play"); }
const char *i18n_pet_act_clean(void) { return pick("清洁", "Clean"); }
const char *i18n_pet_act_fit(void) { return pick("健身", "Fit"); }
const char *i18n_pet_act_travel(void) { return pick("旅行", "Trip"); }
const char *i18n_pet_hint(void) { return pick("L/R选 B执行 A返回", "L/R Sel B Do A Back"); }
const char *i18n_pet_need_time(void) { return pick("请先设置日期时间", "Set date/time first"); }
const char *i18n_pet_toast_feed(void) { return pick("吃饱啦!", "Yummy!"); }
const char *i18n_pet_toast_play(void) { return pick("真开心!", "Fun!"); }
const char *i18n_pet_toast_clean(void) { return pick("好干净!", "Fresh!"); }
const char *i18n_pet_toast_fit(void) { return pick("练够啦!", "Pumped!"); }
const char *i18n_pet_toast_travel(void) { return pick("旅途愉快!", "Bon voyage!"); }
const char *i18n_pet_call_hungry(void) { return pick("饿了!", "Hungry!"); }
const char *i18n_pet_call_bored(void) { return pick("好无聊!", "Bored!"); }
const char *i18n_pet_call_dirty(void) { return pick("好脏!", "Dirty!"); }
const char *i18n_pet_sick(void) { return pick("生病了...", "Sick..."); }
const char *i18n_pet_sleeping(void) { return pick("睡觉中 Zzz", "Sleeping Zzz"); }
const char *i18n_pet_need_medicine(void) { return pick("生病了,先吃药", "Sick — medicine first"); }
const char *i18n_pet_medicine_ok(void) { return pick("药吃完了,好多了", "Medicine helped!"); }
const char *i18n_pet_lights_off(void) { return pick("关灯睡觉~", "Lights out..."); }
const char *i18n_pet_lights_on(void) { return pick("早上好!", "Good morning!"); }
const char *i18n_pet_act_medicine(void) { return pick("吃药", "Medicine"); }
const char *i18n_pet_act_lights_off(void) { return pick("关灯", "Lights Off"); }
const char *i18n_pet_act_lights_on(void) { return pick("开灯", "Lights On"); }
const char *i18n_pet_wake_early(void) { return pick("被吵醒了,有点烦", "Woken too soon!"); }
const char *i18n_pet_sleep_block(void) { return pick("在睡觉呢...", "Shh, sleeping..."); }
const char *i18n_pet_act_detail(void) { return pick("详情", "Status"); }
const char *i18n_pet_act_job(void) { return pick("兼职", "Part-time"); }
const char *i18n_pet_at_school(void) { return pick("上学中...", "At school..."); }
const char *i18n_pet_at_work(void) { return pick("上班中...", "At work..."); }
const char *i18n_pet_meal_miss(void) { return pick("错过一餐了", "Missed a meal"); }
const char *i18n_pet_meal_done(void) { return pick("这顿吃过了", "Already ate"); }
const char *i18n_pet_duty_block(void) { return pick("现在没空哦", "Busy right now"); }
const char *i18n_pet_job_ok(void) { return pick("赚到金币啦!", "Earned coins!"); }
const char *i18n_pet_job_tired(void) { return pick("太累了,先休息", "Too tired — rest"); }
const char *i18n_pet_call_tired(void) { return pick("好累!", "Exhausted!"); }
const char *i18n_pet_idle(void) { return pick("空闲", "Free"); }
const char *i18n_pet_warehouse(void) { return pick("仓库", "Storage"); }
const char *i18n_pet_farm(void) { return pick("农场", "Farm"); }
const char *i18n_pet_market(void) { return pick("超市", "Market"); }
const char *i18n_pet_cook(void) { return pick("做饭", "Cook"); }
const char *i18n_pet_river(void) { return pick("选河", "River"); }
const char *i18n_pet_sell(void) { return pick("出售", "Sell"); }
const char *i18n_pet_buy(void) { return pick("购买", "Buy"); }
const char *i18n_pet_eat(void) { return pick("食用", "Eat"); }
const char *i18n_pet_hook(void) { return pick("提竿!", "Hook!"); }
const char *i18n_pet_fish_fail(void) { return pick("鱼跑了...", "Got away..."); }
const char *i18n_pet_wh_full(void) { return pick("仓库满了", "Storage full"); }
const char *i18n_pet_no_money(void) { return pick("金币不够", "Not enough"); }
const char *i18n_pet_plant(void) { return pick("种植", "Plant"); }
const char *i18n_pet_harvest(void) { return pick("收获", "Harvest"); }
const char *i18n_pet_collect(void) { return pick("收取", "Collect"); }
const char *i18n_pet_water(void) { return pick("浇水", "Water"); }
const char *i18n_pet_ship(void) { return pick("出货箱", "Shipping"); }
const char *i18n_daily_cut_title(void) { return pick("每日一斩", "Daily Cut"); }
const char *i18n_vocab_title(void) { return pick("单词斩", "Vocab"); }
const char *i18n_vocab_empty(void) {
    return pick("无词库\n请将等级.tsv放入\n/sdcard/vocab", "No deck\nPut level.tsv in\n/sdcard/vocab");
}
const char *i18n_vocab_done(void) { return pick("今日完成!", "Done today!"); }
const char *i18n_vocab_total(void) { return pick("累计认识", "Total known"); }
const char *i18n_vocab_meaning(void) { return pick("释义", "Meaning"); }
const char *i18n_vocab_meaning_hidden(void) {
    return pick("释义：点 B 查看", "Meaning: press B");
}
const char *i18n_vocab_hint_front(void) {
    return pick("B释义 左美 右英", "B mean L US R UK");
}
const char *i18n_vocab_hint_back(void) {
    return pick("上认识 下再看", "Up OK Dn again");
}
const char *i18n_vocab_hint_done(void) {
    return pick("A返回选难度", "A back to levels");
}
const char *i18n_vocab_hint_levels(void) {
    return pick("UP/DN选难度 B开始", "UP/DN level B start");
}
const char *i18n_vocab_no_wav(void) {
    return pick("无读音 vocab/audio/", "No audio in vocab/audio/");
}
const char *i18n_vocab_no_us(void) { return pick("无美式读音", "No US audio"); }
const char *i18n_vocab_no_uk(void) { return pick("无英式读音", "No UK audio"); }
const char *i18n_vocab_lv_primary(void) { return pick("小学", "Primary"); }
const char *i18n_vocab_lv_junior(void) { return pick("初中", "Junior"); }
const char *i18n_vocab_lv_senior(void) { return pick("高中", "Senior"); }
const char *i18n_vocab_lv_cet4(void) { return pick("四级", "CET-4"); }
const char *i18n_vocab_lv_cet6(void) { return pick("六级", "CET-6"); }
const char *i18n_vocab_summary_title(void) { return pick("今日斩词战绩", "Today's result"); }
const char *i18n_vocab_summary_hint(void) {
    return pick("B/A返回 5秒后自动", "B/A back · auto 5s");
}
const char *i18n_vocab_rank_noob(void) { return pick("斩词菜鸟", "Vocab Rookie"); }
const char *i18n_vocab_rank_entry(void) { return pick("斩词入门", "Vocab Beginner"); }
const char *i18n_vocab_rank_pro(void) { return pick("斩词精通", "Vocab Expert"); }
const char *i18n_vocab_rank_master(void) { return pick("斩词宗师", "Vocab Master"); }
const char *i18n_vocab_rank_king(void) { return pick("斩词王者", "Vocab King"); }
const char *i18n_vocab_rank_name(uint8_t rank)
{
    switch (rank) {
    case APP_VOCAB_RANK_ENTRY:  return i18n_vocab_rank_entry();
    case APP_VOCAB_RANK_PRO:    return i18n_vocab_rank_pro();
    case APP_VOCAB_RANK_MASTER: return i18n_vocab_rank_master();
    case APP_VOCAB_RANK_KING:   return i18n_vocab_rank_king();
    case APP_VOCAB_RANK_NOOB:
    default:                    return i18n_vocab_rank_noob();
    }
}
const char *i18n_vocab_set_title(void) { return pick("单词设置", "Vocab Set"); }
const char *i18n_vocab_set_level(void) { return pick("难度等级", "Level"); }
const char *i18n_vocab_set_order(void) { return pick("阅读顺序", "Order"); }
const char *i18n_vocab_set_daily(void) { return pick("每日斩词", "Daily N"); }
const char *i18n_vocab_set_accent(void) { return pick("默认口音", "Accent"); }
const char *i18n_vocab_accent_uk(void) { return pick("英式", "UK"); }
const char *i18n_vocab_accent_us(void) { return pick("美式", "US"); }
const char *i18n_vocab_order_shuf(void) { return pick("乱序", "Shuffle"); }
const char *i18n_vocab_order_seq(void) { return pick("顺序", "Sequential"); }
const char *i18n_vocab_career_total(void) { return pick("生涯认识", "Career known"); }
const char *i18n_vocab_career_days(void) { return pick("学习天数", "Study days"); }
const char *i18n_vocab_career_known(void) { return pick("认识", " known"); }
const char *i18n_set_vocab(void) { return pick("单词设置", "Vocab"); }
const char *i18n_idiom_title(void) { return pick("成语斩", "Idiom"); }
const char *i18n_idiom_empty(void) {
    return pick("无词库\n请放入\n/sdcard/idiom", "No deck\nPut files in\n/sdcard/idiom");
}
const char *i18n_idiom_done(void) { return pick("今日完成!", "Done today!"); }
const char *i18n_idiom_hint_front(void) {
    return pick("B释义 左朗诵 A退", "B:mean L:audio A:back");
}
const char *i18n_idiom_hint_back(void) {
    return pick("右翻页 上认识 下再看", "R:page Up:know Down:again");
}
const char *i18n_idiom_hint_done(void) { return pick("A返回菜单", "A:menu"); }
const char *i18n_idiom_no_audio(void) { return pick("无朗诵音频", "No audio"); }
const char *i18n_idiom_summary_title(void) { return pick("今日成语战绩", "Idiom result"); }
const char *i18n_idiom_summary_hint(void) {
    return pick("5秒后返回 或按键", "Back in 5s / key");
}
const char *i18n_idiom_meaning_hidden(void) {
    return pick("释义：点 B 查看", "Meaning: press B");
}
const char *i18n_poem_title(void) { return pick("诗词斩", "Poem"); }
const char *i18n_poem_empty(void) {
    return pick("无词库\n请放入\n/sdcard/poem", "No deck\nPut files in\n/sdcard/poem");
}
const char *i18n_poem_done(void) { return pick("今日已斩!", "Done today!"); }
const char *i18n_poem_hint(void) {
    return pick("B译文 下翻页 左朗诵 上掌握", "B:trans D:page L:audio Up:ok");
}
const char *i18n_poem_hint_trans(void) {
    return pick("B赏析 下翻页 左朗诵 A退", "B:note D:page L:audio A:back");
}
const char *i18n_poem_hint_note(void) {
    return pick("B原文 下翻页 上掌握 A退", "B:body D:page Up:ok A:back");
}
const char *i18n_poem_hint_done(void) { return pick("A返回菜单", "A:menu"); }
const char *i18n_poem_view_body(void) { return pick("原文", "Text"); }
const char *i18n_poem_view_trans(void) { return pick("白话", "Vern."); }
const char *i18n_poem_view_note(void) { return pick("赏析", "Note"); }
const char *i18n_poem_note_hidden(void) {
    return pick("暂无内容 按B切换", "Empty — press B");
}
const char *i18n_poem_no_audio(void) { return pick("无朗诵音频", "No audio"); }
const char *i18n_poem_summary_title(void) { return pick("今日诗词战绩", "Poem result"); }
const char *i18n_poem_summary_hint(void) {
    return pick("5秒后返回 或按键", "Back in 5s / key");
}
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
const char *i18n_files_title(void) { return pick("文件", "Files"); }
const char *i18n_files_empty(void) { return pick("空目录", "Empty folder"); }
const char *i18n_files_hint(void) {
    return pick("UP/DN B打开 A上级", "UP/DN B Open A Up");
}
const char *i18n_files_wall_ok(void) { return pick("已设为壁纸", "Wallpaper set"); }
const char *i18n_files_wall_bad(void) {
    return pick("不是壁纸\n需160x128 .bin", "Not wallpaper\nNeed 160x128 .bin");
}
const char *i18n_settings_title(void) { return pick("设置", "Settings"); }
const char *i18n_set_display(void) { return pick("显示设置", "Display"); }
const char *i18n_set_language(void) { return pick("语言选择", "Language"); }
const char *i18n_set_time(void) { return pick("日期时间", "Date & Time"); }
const char *i18n_time_year(void) { return pick("年", "Year"); }
const char *i18n_time_month(void) { return pick("月", "Month"); }
const char *i18n_time_day(void) { return pick("日", "Day"); }
const char *i18n_time_hour(void) { return pick("时", "Hour"); }
const char *i18n_time_min(void) { return pick("分", "Min"); }
const char *i18n_dlg_time_hint(void) {
    return pick("左右选字段 上下调", "L/R field  U/D adj");
}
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
const char *i18n_battery(void) { return pick("电量", "Battery"); }
const char *i18n_humidity(void) { return pick("湿度", "Humidity"); }
const char *i18n_light(void) { return pick("光照", "Light"); }
const char *i18n_humidity_na(void) { return pick("无传感器", "N/A"); }
const char *i18n_about_title(void) { return pick("关于", "About"); }
const char *i18n_version(void) { return pick("软件版本", "Version"); }
const char *i18n_build_time(void) { return pick("编译时间", "Build"); }
const char *i18n_author(void) { return pick("作者", "Author"); }
const char *i18n_nav_hint(void) { return pick("UP/DN B确定 A返回", "UP/DN B OK A Back"); }
const char *i18n_no_sd_card(void) { return pick("未检测到内存卡", "No SD card"); }
const char *i18n_midi_title(void) { return pick("MIDI", "MIDI"); }
const char *i18n_midi_sf2_title(void) { return pick("音色库", "SoundFont"); }
const char *i18n_midi_empty(void) {
    return pick("无 MIDI\n请放入 .mid 到\n/sdcard/midi", "No MIDI\nPut .mid in\n/sdcard/midi");
}
const char *i18n_midi_no_sf2(void) {
    return pick("无 SF2\n请放入 .sf2 到\n/sdcard/soundfonts", "No SF2\nPut .sf2 in\n/sdcard/soundfonts");
}
const char *i18n_midi_playing(void) { return pick("播放中", "Playing"); }
const char *i18n_midi_loading(void) { return pick("加载音色中…", "Loading SF2…"); }
const char *i18n_midi_loading_mid(void) { return pick("加载曲目中…", "Loading MIDI…"); }
const char *i18n_midi_load_fail(void) { return pick("加载失败", "Load failed"); }
const char *i18n_midi_hint_list(void) { return pick("B播 左音色 A返", "B play L SF2 A back"); }
const char *i18n_midi_hint_sf2(void) { return pick("B选中加载 A返回", "B load A back"); }
const char *i18n_midi_hint_play(void) { return pick("Hold B:list", "Hold B:list"); }
const char *i18n_midi_hub_title(void) { return pick("MIDI 模式", "MIDI Mode"); }
const char *i18n_midi_hub_songs(void) { return pick("曲目播放", "Play songs"); }
const char *i18n_midi_hub_practice(void) { return pick("六键练习", "6-key practice"); }
const char *i18n_midi_hub_hint(void) { return pick("B进入 A回音色", "B enter A SF2"); }
const char *i18n_midi_prac_free(void) { return pick("自由弹", "Free play"); }
const char *i18n_midi_prac_follow(void) { return pick("跟奏", "Follow"); }
const char *i18n_midi_prac_hint(void) { return pick("长按B切换 长按A返回", "Hold B:mode Hold A:back"); }
const char *i18n_midi_bt_blocked(void) {
    return pick("蓝牙已连接\n请先断开蓝牙\n再使用 MIDI",
                "Bluetooth on\nDisconnect BT\nto use MIDI");
}
