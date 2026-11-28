#pragma once
#include <windows.h>

enum {
    STATS_RANGE_TODAY = 0,
    STATS_RANGE_WEEK = 1,
    STATS_RANGE_MONTH = 2,
    STATS_RANGE_ALL = 3
};

#define STATS_MAX_APPS 64
#define STATS_MAX_COMBOS 128

struct StatsAppEntry {
    WCHAR name[64];
    DWORD keys;
    DWORD mouse;
    DWORD wheel;
    DWORD activeMs;
};

struct StatsComboEntry {
    WCHAR combo[64];
    DWORD count;
};

struct StatsSnapshot {
    DWORD keys;
    DWORD mouse;
    DWORD wheel;
    DWORD activeMs;
    DWORD hours[24];
    DWORD keyCounts[256];
    int appCount;
    StatsAppEntry apps[STATS_MAX_APPS];
    int comboCount;
    StatsComboEntry combos[STATS_MAX_COMBOS];
};

BOOL statsInit(LPCWSTR iniPath);
void statsShutdown();
void statsTick();
void statsOnKey(UINT vk, BOOL up, BOOL injected);
void statsOnMouse(int action);
void statsSnapshot(int range, StatsSnapshot *out);
void statsClear();
BOOL statsExportCsv(LPCWSTR basePath);
BOOL statsGetEnabled();
void statsSetEnabled(BOOL enabled);
BOOL statsGetByApp();
void statsSetByApp(BOOL enabled);
void statsRangeLabel(int range, LPWSTR buf, int cch);
void statsKeyName(UINT vk, LPWSTR buf, int cch);
LPCWSTR statsDataPath();
