#define _CRT_SECURE_NO_WARNINGS
#include "lang.h"

#include <stdio.h>
#include <string>
#include <map>

struct LangPair {
    LPCWSTR zh;
    LPCWSTR en;
};

static const LangPair gPairs[] = {
    // Tray menu
    { L"设置(&S)...", L"Settings(&S)..." },
    { L"统计(&T)...", L"Statistics(&T)..." },
    { L"恢复默认设置(&R)", L"Restore defaults(&R)" },
    { L"显示按键(&D)", L"Show keys(&D)" },
    { L"静音音效(&M)", L"Mute sounds(&M)" },
    { L"开机自启(&A)", L"Start with Windows(&A)" },
    { L"显示小键盘灯(&N)", L"Num Lock indicator(&N)" },
    { L"显示大小写灯(&C)", L"Caps Lock indicator(&C)" },
    { L"打开屏幕键盘(&K)", L"On-Screen Keyboard(&K)" },
    { L"关于(&A)...", L"About(&A)..." },
    { L"退出(&X)", L"Exit(&X)" },

    // Statistics ranges and labels
    { L"今日", L"Today" },
    { L"本周", L"This week" },
    { L"本月", L"This month" },
    { L"全部", L"All time" },
    { L"每小时", L"Hourly" },
    { L"每日趋势", L"Daily trend" },
    { L"按键", L"Key" },
    { L"快捷键", L"Shortcut" },
    { L"次数", L"Count" },
    { L"应用", L"App" },
    { L"点击", L"Clicks" },
    { L"滚轮", L"Wheel" },
    { L"活跃", L"Active" },
    { L"显示全部", L"Show all" },
    { L"暂无数据", L"No data" },
    { L"按键 %u   鼠标 %u   滚轮 %u   活跃 %s   WPM %.1f   应用 %d%s",
      L"Keys %u   Mouse %u   Wheel %u   Active %s   WPM %.1f   Apps %d%s" },
    { L"   [统计已暂停]", L"   [statistics paused]" },
    { L"每小时按键   %s", L"Hourly keys   %s" },
    { L"每日趋势   %s", L"Daily trend   %s" },
    { L"已复制当前范围的统计到剪贴板。",
      L"Statistics for the current range copied to the clipboard." },
    { L"复制失败，剪贴板可能被其他程序占用。",
      L"Copy failed. The clipboard may be in use by another program." },
    { L"已导出「%s」数据，共 4 个文件：daily / keys / combos / apps。",
      L"Exported \"%s\" data to 4 files: daily / keys / combos / apps." },
    { L"导出失败，请检查目标目录是否可写。",
      L"Export failed. Check that the target folder is writable." },

    // Settings tabs and retention
    { L"显示", L"Display" },
    { L"行为", L"Behavior" },
    { L"音效", L"Sound" },
    { L"统计", L"Statistics" },
    { L"永久保留", L"Keep forever" },
    { L"最近 3 个月", L"Last 3 months" },
    { L"最近 6 个月", L"Last 6 months" },
    { L"最近 1 年", L"Last 12 months" },

    // About / updates
    { L"版本 %s", L"Version %s" },
    { L"TypeLens 更新", L"TypeLens Update" },
    { L"无法修改开机启动项。", L"Could not update the startup entry." },
    { L"确定清空所有统计数据吗？此操作不可恢复。", L"Clear all statistics? This cannot be undone." },
    { L"确定恢复所有设置为默认值吗？", L"Restore all settings to their defaults?" },
    { L"恢复默认", L"Restore defaults" },
    { L"无法注册快捷键，请到设置中重新定义显示开关的快捷键。", L"Could not register the hotkey. Set a different display toggle hotkey in Settings." },
    { L"警告", L"Warning" },
    { L"按键延迟(ms)", L"Key delay (ms)" },
    { L"停留时间(ms)", L"Linger (ms)" },
    { L"淡出时长(ms)", L"Fade (ms)" },
    { L"宽度(%)", L"Width (%)" },
    { L"背景不透明度(0-255)", L"Background opacity (0-255)" },
    { L"文字不透明度(0-255)", L"Text opacity (0-255)" },
    { L"边框粗细", L"Border thickness" },
    { L"边框不透明度(0-255)", L"Border opacity (0-255)" },
    { L"标签间距", L"Label spacing" },
    { L"圆角大小", L"Corner radius" },
    { L"文本", L"Text" },
    { L"简约键帽", L"Minimal" },
    { L"Cherry 键帽", L"Cherry" },
    { L"OEM 键帽", L"OEM" },
    { L"SA 球帽", L"SA" },
    { L"苹果键帽", L"Apple" },
    { L"霓虹键帽", L"Neon" },
    { L"自定义", L"Custom" },
    { L"立体灰", L"3D Gray" },
    { L"立体黑", L"3D Black" },
    { L"复古米白", L"Retro Beige" },
    { L"金属蓝", L"Metal Blue" },
    { L"糖果立体", L"Candy 3D" },
    { L"从右侧", L"From right" },
    { L"从左侧", L"From left" },
    { L"下方", L"Bottom" },
    { L"上方", L"Top" },
    { L"文本：显示中文按键名；其余选项用彩色圆角键帽显示特殊键和鼠标动作。", L"Text: shows localized key names; other styles draw special keys and mouse actions as colored keycaps." },
    { L"选择按键音效主题。音效文件位于程序目录的 sound 文件夹，可自行添加同名文件夹扩展。", L"Choose a key sound theme. Sound files live in the sound folder next to the exe; add your own folder to extend." },
    { L"点击后按下组合键即可设置显示开关快捷键（例如 Alt + B）。", L"Click, then press a key combination to set the display toggle hotkey (for example Alt + B)." },
    { L"拖动滑块设置 5-100，表示输入条占屏幕可用宽度的百分比。", L"Drag to set 5-100, the input bar width as a percentage of the available screen width." },
    { L"勾选后键帽文字使用「选择字体」里的字体、粗细和「文字颜色」；不勾选则保持键盘印字效果。", L"When checked, keycap text uses the chosen font, weight and text color; otherwise it keeps the printed-key look." },
    { L"为键帽添加立体浮雕效果。立体键帽样式已内置立体效果，因此该开关会自动勾选并禁用。", L"Add a 3D bevel to keycaps. 3D styles already include it, so this option is checked and disabled for them." },
    { L"退格", L"Backspace" },
    { L"清除", L"Clear" },
    { L"回车", L"Enter" },
    { L"暂停", L"Pause" },
    { L"大写锁定", L"Caps Lock" },
    { L"假名", L"Kana" },
    { L"汉字", L"Kanji" },
    { L"转换", L"Convert" },
    { L"不转换", L"No Convert" },
    { L"接受", L"Accept" },
    { L"模式切换", L"Mode Change" },
    { L"空格", L"Space" },
    { L"上一页", L"Page Up" },
    { L"下一页", L"Page Down" },
    { L"行尾", L"End" },
    { L"行首", L"Home" },
    { L"选择", L"Select" },
    { L"打印", L"Print" },
    { L"执行", L"Execute" },
    { L"截图", L"Print Screen" },
    { L"插入", L"Insert" },
    { L"删除", L"Delete" },
    { L"帮助", L"Help" },
    { L"菜单", L"Menu" },
    { L"睡眠", L"Sleep" },
    { L"乘", L"Numpad *" },
    { L"加", L"Numpad +" },
    { L"分隔符", L"Numpad ," },
    { L"减", L"Numpad -" },
    { L"小数点", L"Numpad ." },
    { L"除", L"Numpad /" },
    { L"数字锁定", L"Num Lock" },
    { L"滚动锁定", L"Scroll Lock" },
    { L"浏览器后退", L"Browser Back" },
    { L"浏览器前进", L"Browser Forward" },
    { L"浏览器刷新", L"Browser Refresh" },
    { L"浏览器停止", L"Browser Stop" },
    { L"浏览器搜索", L"Browser Search" },
    { L"浏览器收藏", L"Browser Favorites" },
    { L"浏览器主页", L"Browser Home" },
    { L"静音", L"Mute" },
    { L"音量减", L"Volume Down" },
    { L"音量加", L"Volume Up" },
    { L"下一曲", L"Next Track" },
    { L"上一曲", L"Previous Track" },
    { L"停止播放", L"Stop" },
    { L"播放/暂停", L"Play/Pause" },
    { L"打开邮件", L"Mail" },
    { L"媒体选择", L"Media Select" },
    { L"应用1", L"App 1" },
    { L"应用2", L"App 2" },
    { L"鼠标移动", L"Mouse Move" },
    { L"左键按下", L"Left Down" },
    { L"左键松开", L"Left Up" },
    { L"左键双击", L"Left Double-click" },
    { L"右键按下", L"Right Down" },
    { L"右键松开", L"Right Up" },
    { L"右键双击", L"Right Double-click" },
    { L"中键按下", L"Middle Down" },
    { L"中键松开", L"Middle Up" },
    { L"中键双击", L"Middle Double-click" },
    { L"滚轮", L"Wheel" },
    { L"侧键按下", L"Side Down" },
    { L"侧键松开", L"Side Up" },
    { L"侧键双击", L"Side Double-click" },
    { L"横向滚轮", L"Horizontal Wheel" },
    { L"左键", L"Left" },
    { L"右键", L"Right" },
    { L"中键", L"Middle" },
    { L"%s上", L"%s up" },
    { L"%s下", L"%s down" },
    { L"外观", L"Appearance" },
    { L"TypeLens 统计", L"TypeLens Statistics" },
    { L"已导出「%s」数据，共 4 个文件：daily / keys / combos / apps。", L"Exported \"%s\" data to 4 files: daily / keys / combos / apps." },
    { L"数据目录：%s（按月分片保存）", L"Data folder: %s (monthly shards)" },
    { L"数据文件不可写，统计数据只在本次运行中保留。", L"The data folder is not writable; statistics are kept for this run only." },
    { L"正在检查更新...", L"Checking for updates..." },
    { L"当前已是最新版本（v%s）。", L"You are up to date (v%s)." },
    { L"发现新版本 v%s（当前 v%s），可下载并自动安装。",
      L"New version v%s available (current v%s)." },
    { L"检查失败：%s", L"Check failed: %s" },
    { L"点击「检查更新」查看是否有新版本。",
      L"Click \"Check for updates\" to look for a new version." },
    { L"每天", L"Every day" },
    { L"每 3 天", L"Every 3 days" },
    { L"每周", L"Weekly" },
    { L"每月", L"Monthly" },
    { L"跟随系统", L"Follow system" },
    { L"中文", L"Chinese" },
    { L"English", L"English" },
    { L"发现新版本", L"New version available" },
    { L"最新版本 v%s，是否查看更新？", L"Latest version v%s. View the update?" },
    { L"查看更新", L"View update" },
    { L"打开下载页", L"Open download page" },
    { L"稍后", L"Later" },
    { L"检查更新", L"Check for updates" },
    { L"下载并安装", L"Download and install" },
    { L"TypeLens 按键显示", L"TypeLens keystroke display" },
    { L"小键盘灯：开", L"Num Lock: on" },
    { L"小键盘灯：关", L"Num Lock: off" },
    { L"大写锁定：开", L"Caps Lock: on" },
    { L"大写锁定：关", L"Caps Lock: off" },
    { L"数据目录：%s（按月分片保存）", L"Data folder: %s (monthly shards)" },
    { L"数据文件不可写，统计数据只在本次运行中保留。", L"The data folder is not writable; statistics are kept for this run only." },
    { L"快捷键\n", L"Shortcuts\n" },
    { L"按键次数\n", L"Key counts\n" },
    { L"应用统计\n", L"Applications\n" },
    { L"（无）", L"(none)" },
    { L"TypeLens 统计（%s）\n", L"TypeLens statistics (%s)\n" },
    { L"  %s  %u\n", L"  %s  %u\n" },
    { L"  %s  按键 %u  点击 %u  滚轮 %u  活跃 %s\n", L"  %s  keys %u  clicks %u  wheel %u  active %s\n" },
    { L"清空当前范围", L"Clear current range" },
    { L"清除 3 个月前", L"Clear older than 3 months" },
    { L"清除 6 个月前", L"Clear older than 6 months" },
    { L"清除 1 年前", L"Clear older than 1 year" },
    { L"清空全部数据", L"Clear all data" },
    { L"取消", L"Cancel" },
    { L"要清空哪些统计数据？", L"What statistics do you want to clear?" },
    { L"当前范围：%s\n「清除 N 个月前」会保留最近 N 个月，删除更早的记录。\n此操作不可恢复。",
      L"Current range: %s\n\"Clear older than N months\" keeps the last N months and deletes older records.\nThis cannot be undone." },
    { L"便携版请打开下载页手动替换程序文件。\n安装版可以在「关于」窗口中直接更新。",
      L"Portable copy: open the download page and replace the program files manually.\nThe installed copy can update directly from the About window." },
    { L"无法启动安装程序，请打开下载页手动更新。",
      L"Could not start the installer. Open the download page to update manually." },
    { L"语言将在重启 TypeLens 后生效。", L"The language will take effect after restarting TypeLens." }
};

static WCHAR gIniPath[MAX_PATH] = L"";
static int gSetting = LANG_SETTING_AUTO;
static BOOL gEnglish = FALSE;
static std::map<std::wstring, std::wstring> gMap;

static void buildMap() {
    gMap.clear();
    for(size_t i = 0; i < _countof(gPairs); i++) {
        gMap[gPairs[i].zh] = gPairs[i].en;
    }
}

static int detectSystem() {
    LANGID id = GetUserDefaultUILanguage();
    return (PRIMARYLANGID(id) == LANG_CHINESE) ? LANG_SETTING_ZH : LANG_SETTING_EN;
}

static void applySetting() {
    int resolved = gSetting;
    if(resolved == LANG_SETTING_AUTO) {
        resolved = detectSystem();
    }
    gEnglish = (resolved == LANG_SETTING_EN) ? TRUE : FALSE;
    SetThreadUILanguage(gEnglish
            ? MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
            : MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED));
}

void langInit(LPCWSTR iniPath) {
    wcscpy_s(gIniPath, iniPath ? iniPath : L"");
    WCHAR buf[16] = L"auto";
    GetPrivateProfileStringW(L"KeyCastOW", L"language", L"auto", buf, 16, gIniPath);
    if(!_wcsicmp(buf, L"zh")) {
        gSetting = LANG_SETTING_ZH;
    } else if(!_wcsicmp(buf, L"en")) {
        gSetting = LANG_SETTING_EN;
    } else {
        gSetting = LANG_SETTING_AUTO;
    }
    buildMap();
    applySetting();
}

int langGetSetting() {
    return gSetting;
}

void langSetSetting(int setting) {
    if(setting != LANG_SETTING_AUTO && setting != LANG_SETTING_ZH
            && setting != LANG_SETTING_EN) {
        setting = LANG_SETTING_AUTO;
    }
    gSetting = setting;
    const WCHAR* value = (setting == LANG_SETTING_ZH) ? L"zh"
            : (setting == LANG_SETTING_EN ? L"en" : L"auto");
    // The UI is rebuilt on the next launch; switching the thread language
    // mid-run would leave already-created dialogs in the old language.
    WritePrivateProfileStringW(L"KeyCastOW", L"language", value, gIniPath);
}

BOOL langIsEnglish() {
    return gEnglish;
}

LPCWSTR langText(LPCWSTR zh) {
    if(!gEnglish || !zh) {
        return zh;
    }
    std::map<std::wstring, std::wstring>::iterator it = gMap.find(zh);
    if(it != gMap.end()) {
        return it->second.c_str();
    }
    return zh;
}
