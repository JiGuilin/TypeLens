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

// Per-day entry caps for the stored data. A day keeps only its busiest apps
// and shortcuts so a misbehaving process cannot bloat the statistics file.
#define STATS_DAY_MAX_APPS 50
#define STATS_DAY_MAX_COMBOS 100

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

// One point of the daily trend series. Long ranges are bucketed, so date is
// the first day covered by the point.
struct StatsDayPoint {
    int date;      // YYYYMMDD
    DWORD keys;
    DWORD mouse;
    DWORD wheel;
    DWORD activeMs;
};

BOOL statsInit(LPCWSTR iniPath);
void statsShutdown();
void statsTick();
void statsOnKey(UINT vk, BOOL up, BOOL injected);
void statsOnMouse(int action);
void statsSnapshot(int range, StatsSnapshot *out);
int statsTrendSeries(int range, StatsDayPoint *out, int max);
void statsClear();
void statsClearRange(int range);
void statsClearBefore(int cutoffDate);
int statsMonthsAgoDate(int months);
void statsSetRetentionMonths(int months);
int statsGetRetentionMonths();
void statsApplyRetention();
BOOL statsExportCsv(LPCWSTR basePath, int range);
BOOL statsGetEnabled();
void statsSetEnabled(BOOL enabled);
BOOL statsGetByApp();
void statsSetByApp(BOOL enabled);
void statsRangeLabel(int range, LPWSTR buf, int cch);
// Span actually plotted by the trend chart (wider than the selected range
// when that range covers a single day).
void statsTrendLabel(int range, LPWSTR buf, int cch);
void statsKeyName(UINT vk, LPWSTR buf, int cch);
LPCWSTR statsDataPath();
