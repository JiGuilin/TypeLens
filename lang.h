#pragma once
#include <windows.h>

enum {
    LANG_SETTING_AUTO = 0,
    LANG_SETTING_ZH = 1,
    LANG_SETTING_EN = 2
};

void langInit(LPCWSTR iniPath);
int langGetSetting();
void langSetSetting(int setting);
BOOL langIsEnglish();

// Returns the English translation when English is active, otherwise the
// original Chinese string. Unknown strings fall back to Chinese.
LPCWSTR langText(LPCWSTR zh);

#define T(zh) langText(zh)
