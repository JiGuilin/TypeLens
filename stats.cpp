#define _CRT_SECURE_NO_WARNINGS
#include "stats.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <psapi.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#pragma comment(lib, "psapi.lib")

struct AppStat {
    DWORD keys;
    DWORD mouse;
    DWORD wheel;
    DWORD activeMs;
    AppStat() : keys(0), mouse(0), wheel(0), activeMs(0) {}
};

struct DayStat {
    DWORD keys;
    DWORD mouse;
    DWORD wheel;
    DWORD activeMs;
    DWORD hours[24];
    DWORD keyCounts[256];
    std::map<std::wstring, AppStat> apps;
    std::map<std::wstring, DWORD> combos;
    DayStat() : keys(0), mouse(0), wheel(0), activeMs(0) {
        memset(hours, 0, sizeof(hours));
        memset(keyCounts, 0, sizeof(keyCounts));
    }
};

// A day should never carry an unbounded number of app or shortcut entries: one
// misbehaving program with changing names would otherwise bloat a shard.
// Entries are ranked by activity and only the top ones are kept.
static void trimDayStats(DayStat &day) {
    if(day.apps.size() > STATS_DAY_MAX_APPS) {
        std::vector<std::pair<DWORD, std::wstring> > ranked;
        ranked.reserve(day.apps.size());
        for(std::map<std::wstring, AppStat>::iterator it = day.apps.begin();
                it != day.apps.end(); ++it) {
            DWORD weight = it->second.keys + it->second.mouse + it->second.wheel;
            ranked.push_back(std::make_pair(weight, it->first));
        }
        std::sort(ranked.begin(), ranked.end());
        std::set<std::wstring> keep;
        for(size_t i = ranked.size() - STATS_DAY_MAX_APPS; i < ranked.size(); i++) {
            keep.insert(ranked[i].second);
        }
        for(std::map<std::wstring, AppStat>::iterator it = day.apps.begin();
                it != day.apps.end(); ) {
            if(keep.count(it->first)) {
                ++it;
            } else {
                it = day.apps.erase(it);
            }
        }
    }
    if(day.combos.size() > STATS_DAY_MAX_COMBOS) {
        std::vector<std::pair<DWORD, std::wstring> > ranked;
        ranked.reserve(day.combos.size());
        for(std::map<std::wstring, DWORD>::iterator it = day.combos.begin();
                it != day.combos.end(); ++it) {
            ranked.push_back(std::make_pair(it->second, it->first));
        }
        std::sort(ranked.begin(), ranked.end());
        std::set<std::wstring> keep;
        for(size_t i = ranked.size() - STATS_DAY_MAX_COMBOS; i < ranked.size(); i++) {
            keep.insert(ranked[i].second);
        }
        for(std::map<std::wstring, DWORD>::iterator it = day.combos.begin();
                it != day.combos.end(); ) {
            if(keep.count(it->first)) {
                ++it;
            } else {
                it = day.combos.erase(it);
            }
        }
    }
}

static std::map<int, DayStat> gDays;
// Statistics live in monthly shards: typelens.YYYY-MM.stats. Only the months in
// gDirtyMonths are rewritten when flushing, so a year of history never causes a
// full-file rewrite.
static WCHAR gDataDir[MAX_PATH] = L"";
static std::set<int> gDirtyMonths;
static BOOL gDirty = FALSE;
static DWORD gLastFlush = 0;
static DWORD gLastChange = 0;
static BOOL gEnabled = TRUE;
static BOOL gByApp = TRUE;
static int gRetentionMonths = 0;
static BOOL gKeyDown[256];
static DWORD gLastKeyTick = 0;
static int gCurrentDate = 0;
static WCHAR gAppName[64] = L"unknown";
static HWND gAppWnd = NULL;
static DWORD gAppTick = 0;

// Key names are resolved once per virtual-key code. statsKeyName() is called
// from the keyboard hook for every shortcut, so caching keeps MapVirtualKeyW()
// and GetKeyNameTextW() off that path.
struct KeyNameCacheEntry {
    WCHAR name[64];
    BOOL valid;
};
static KeyNameCacheEntry gKeyNames[256];

static void flushStats();

static int dateKey(const SYSTEMTIME &st) {
    return (int)st.wYear * 10000 + (int)st.wMonth * 100 + (int)st.wDay;
}

static void dateString(int key, LPWSTR buf, int cch) {
    swprintf_s(buf, cch, L"%04d-%02d-%02d",
            key / 10000, (key / 100) % 100, key % 100);
}

static int parseDate(LPCWSTR s) {
    int y = 0, m = 0, d = 0;
    if(swscanf_s(s, L"%d-%d-%d", &y, &m, &d) != 3) {
        return 0;
    }
    if(y < 2000 || m < 1 || m > 12 || d < 1 || d > 31) {
        return 0;
    }
    return y * 10000 + m * 100 + d;
}

static int shiftDate(int key, int days) {
    SYSTEMTIME st;
    ZeroMemory(&st, sizeof(st));
    st.wYear = (WORD)(key / 10000);
    st.wMonth = (WORD)((key / 100) % 100);
    st.wDay = (WORD)(key % 100);
    FILETIME ft;
    if(!SystemTimeToFileTime(&st, &ft)) {
        return key;
    }
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    u.QuadPart += (LONGLONG)days * 864000000000LL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    SYSTEMTIME out;
    if(!FileTimeToSystemTime(&ft, &out)) {
        return key;
    }
    return dateKey(out);
}

// Inclusive first/last day keys covered by a statistics range. The local
// midnight of "today" is the upper bound, week starts on Monday and the month
// starts on the 1st, matching what the statistics window aggregates.
static void rangeBounds(int range, int *first, int *last) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    int today = dateKey(now);

    if(range == STATS_RANGE_ALL) {
        *first = 0;
        *last = 0x7FFFFFFF;
        return;
    }
    if(range == STATS_RANGE_WEEK) {
        int daysSinceMonday = (now.wDayOfWeek == 0) ? 6 : now.wDayOfWeek - 1;
        *first = shiftDate(today, -daysSinceMonday);
    } else if(range == STATS_RANGE_MONTH) {
        *first = (int)now.wYear * 10000 + (int)now.wMonth * 100 + 1;
    } else {
        *first = today;
    }
    *last = today;
}

// Bounds for the trend chart. A range that covers a single day cannot be drawn
// as a line, so it is widened to the last seven days; the chart title reports
// the span that is actually plotted.
static void trendBounds(int range, int *first, int *last) {
    rangeBounds(range, first, last);
    if(range == STATS_RANGE_ALL) {
        if(gDays.empty()) {
            *first = 0;
            *last = 0;
            return;
        }
        *first = gDays.begin()->first;
        *last = gDays.rbegin()->first;
    }
    if(*first > 0 && *last >= *first && shiftDate(*first, 1) > *last) {
        *first = shiftDate(*last, -6);
    }
}

static BOOL dayInRange(int key, int first, int last) {
    return key >= first && key <= last;
}

// Probes a directory by creating and removing a temporary file inside it.
static BOOL canWriteDir(LPCWSTR dir) {
    WCHAR tmp[MAX_PATH];
    swprintf_s(tmp, MAX_PATH, L"%s\\typelens.probe", dir);
    FILE *f = _wfopen(tmp, L"w");
    if(!f) {
        return FALSE;
    }
    fclose(f);
    DeleteFileW(tmp);
    return TRUE;
}

static DayStat& currentDay() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    int d = dateKey(st);
    if(d != gCurrentDate) {
        if(gDirty) {
            flushStats();
        }
        gCurrentDate = d;
        gLastKeyTick = 0;
        statsApplyRetention();
    }
    gDirtyMonths.insert(d / 100);
    return gDays[d];
}

static const WCHAR* currentApp() {
    if(!gByApp) {
        return L"";
    }
    HWND h = GetForegroundWindow();
    DWORD now = GetTickCount();
    if(h != gAppWnd || (now - gAppTick) > 2000) {
        gAppWnd = h;
        wcscpy_s(gAppName, L"unknown");
        DWORD pid = 0;
        if(h) {
            GetWindowThreadProcessId(h, &pid);
        }
        if(pid) {
            HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                    FALSE, pid);
            if(p) {
                WCHAR path[MAX_PATH];
                if(GetModuleFileNameExW(p, NULL, path, MAX_PATH) > 0) {
                    const WCHAR* base = wcsrchr(path, L'\\');
                    base = base ? base + 1 : path;
                    wcsncpy_s(gAppName, 64, base, _TRUNCATE);
                }
                CloseHandle(p);
            }
        }
        gAppTick = now;
    }
    return gAppName;
}

static BOOL isModifierVk(UINT vk) {
    switch(vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
            return TRUE;
        default:
            return FALSE;
    }
}

// Builds a canonical combo name such as "Ctrl+Shift+C" from the modifiers
// held at this moment plus the main key. Returns FALSE when no modifier is
// held, because a bare key is already covered by the per-key statistics.
static BOOL isCharacterVk(UINT vk) {
    if((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        return TRUE;
    }
    switch(vk) {
        case VK_SPACE:
        case VK_OEM_1:
        case VK_OEM_PLUS:
        case VK_OEM_COMMA:
        case VK_OEM_MINUS:
        case VK_OEM_PERIOD:
        case VK_OEM_2:
        case VK_OEM_3:
        case VK_OEM_4:
        case VK_OEM_5:
        case VK_OEM_6:
        case VK_OEM_7:
        case VK_OEM_8:
        case VK_OEM_102:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL buildCombo(UINT vk, LPWSTR buf, int cch) {
    BOOL modCtrl = (GetAsyncKeyState(VK_LCONTROL) & 0x8000)
            || (GetAsyncKeyState(VK_RCONTROL) & 0x8000);
    BOOL modAlt = (GetAsyncKeyState(VK_LMENU) & 0x8000)
            || (GetAsyncKeyState(VK_RMENU) & 0x8000);
    BOOL modShift = (GetAsyncKeyState(VK_LSHIFT) & 0x8000)
            || (GetAsyncKeyState(VK_RSHIFT) & 0x8000);
    BOOL modWin = (GetAsyncKeyState(VK_LWIN) & 0x8000)
            || (GetAsyncKeyState(VK_RWIN) & 0x8000);

    const WCHAR *parts[4];
    int partCount = 0;
    if(modCtrl) {
        parts[partCount++] = L"Ctrl";
    }
    if(modAlt) {
        parts[partCount++] = L"Alt";
    }
    if(modShift) {
        parts[partCount++] = L"Shift";
    }
    if(modWin) {
        parts[partCount++] = L"Win";
    }
    if(partCount == 0) {
        return FALSE;
    }
    // Shift+letter/digit is just typing a capital letter or symbol, not a
    // shortcut, so keep those out of the combo statistics.
    if(modShift && !modCtrl && !modAlt && !modWin && isCharacterVk(vk)) {
        return FALSE;
    }

    WCHAR name[64];
    statsKeyName(vk, name, 64);

    int pos = 0;
    for(int i = 0; i < partCount && pos < cch - 1; i++) {
        const WCHAR *p = parts[i];
        while(*p && pos < cch - 1) {
            buf[pos++] = *p++;
        }
        if(pos < cch - 1) {
            buf[pos++] = L'+';
        }
    }
    const WCHAR *kn = name;
    while(*kn && pos < cch - 1) {
        buf[pos++] = *kn++;
    }
    buf[pos] = L'\0';
    return TRUE;
}

static void markDirty() {
    gDirty = TRUE;
    gLastChange = GetTickCount();
}

void statsOnKey(UINT vk, BOOL up, BOOL injected) {
    if(vk > 255) {
        if(up) {
            gKeyDown[vk & 0xFF] = FALSE;
        }
        return;
    }
    if(up) {
        gKeyDown[vk] = FALSE;
        return;
    }
    if(injected || !gEnabled) {
        return;
    }
    if(gKeyDown[vk]) {
        return;
    }
    gKeyDown[vk] = TRUE;

    DayStat &day = currentDay();
    day.keys++;
    day.keyCounts[vk]++;

    SYSTEMTIME st;
    GetLocalTime(&st);
    day.hours[st.wHour]++;

    DWORD now = GetTickCount();
    DWORD delta = (gLastKeyTick != 0) ? (now - gLastKeyTick) : 0;
    if(delta <= 2000) {
        day.activeMs += delta;
    }
    gLastKeyTick = now;

    if(gByApp) {
        const WCHAR* app = currentApp();
        if(app && app[0]) {
            AppStat &a = day.apps[app];
            a.keys++;
            if(delta <= 2000) {
                a.activeMs += delta;
            }
        }
    }

    if(!isModifierVk(vk)) {
        WCHAR combo[64];
        if(buildCombo(vk, combo, 64)) {
            day.combos[combo]++;
        }
    }
    markDirty();
}

void statsOnMouse(int action) {
    if(!gEnabled) {
        return;
    }
    BOOL click = (action == 1 || action == 3 || action == 4 || action == 6
            || action == 7 || action == 9 || action == 11 || action == 13);
    BOOL wheel = (action == 10 || action == 14);
    if(!click && !wheel) {
        return;
    }
    DayStat &day = currentDay();
    if(click) {
        day.mouse++;
    } else {
        day.wheel++;
    }
    if(gByApp) {
        const WCHAR* app = currentApp();
        if(app && app[0]) {
            AppStat &a = day.apps[app];
            if(click) {
                a.mouse++;
            } else {
                a.wheel++;
            }
        }
    }
    markDirty();
}

// Parses one statistics file into gDays. Returns the number of day records
// read so callers can tell an empty or corrupt file from a usable one.
static int loadStatsFile(LPCWSTR path) {
    if(!path || !path[0]) {
        return 0;
    }
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if(GetFileAttributesExW(path, GetFileExInfoStandard, &fad)
            && fad.nFileSizeHigh == 0 && fad.nFileSizeLow == 0) {
        return 0;
    }
    FILE *f = _wfopen(path, L"r, ccs=UTF-16LE");
    if(!f) {
        return 0;
    }
    int days = 0;
    WCHAR line[2048];
    while(fgetws(line, 2048, f)) {
        size_t n = wcslen(line);
        while(n > 0 && (line[n-1] == L'\n' || line[n-1] == L'\r')) {
            line[--n] = L'\0';
        }
        if(!line[0] || line[0] == L'V' || line[0] == L'#') {
            continue;
        }
        WCHAR* ctx = NULL;
        WCHAR* type = wcstok_s(line, L"\t", &ctx);
        if(!type) {
            continue;
        }
        WCHAR* ds = wcstok_s(NULL, L"\t", &ctx);
        if(!ds) {
            continue;
        }
        int date = parseDate(ds);
        if(!date) {
            continue;
        }
        DayStat &day = gDays[date];
        WCHAR* p = NULL;
        if(type[0] == L'D') {
            days++;
            p = wcstok_s(NULL, L"\t", &ctx); if(p) day.keys = (DWORD)wcstoul(p, NULL, 10);
            p = wcstok_s(NULL, L"\t", &ctx); if(p) day.mouse = (DWORD)wcstoul(p, NULL, 10);
            p = wcstok_s(NULL, L"\t", &ctx); if(p) day.wheel = (DWORD)wcstoul(p, NULL, 10);
            p = wcstok_s(NULL, L"\t", &ctx); if(p) day.activeMs = (DWORD)wcstoul(p, NULL, 10);
        } else if(type[0] == L'K') {
            p = wcstok_s(NULL, L"\t", &ctx);
            UINT vk = p ? (UINT)wcstoul(p, NULL, 16) : 0;
            p = wcstok_s(NULL, L"\t", &ctx);
            if(vk < 256 && p) {
                day.keyCounts[vk] = (DWORD)wcstoul(p, NULL, 10);
            }
        } else if(type[0] == L'H') {
            p = wcstok_s(NULL, L"\t", &ctx);
            UINT hour = p ? (UINT)wcstoul(p, NULL, 10) : 99;
            p = wcstok_s(NULL, L"\t", &ctx);
            if(hour < 24 && p) {
                day.hours[hour] = (DWORD)wcstoul(p, NULL, 10);
            }
        } else if(type[0] == L'A') {
            p = wcstok_s(NULL, L"\t", &ctx);
            if(p && p[0]) {
                AppStat &a = day.apps[p];
                WCHAR* v = wcstok_s(NULL, L"\t", &ctx); if(v) a.keys = (DWORD)wcstoul(v, NULL, 10);
                v = wcstok_s(NULL, L"\t", &ctx); if(v) a.mouse = (DWORD)wcstoul(v, NULL, 10);
                v = wcstok_s(NULL, L"\t", &ctx); if(v) a.wheel = (DWORD)wcstoul(v, NULL, 10);
                v = wcstok_s(NULL, L"\t", &ctx); if(v) a.activeMs = (DWORD)wcstoul(v, NULL, 10);
            }
        } else if(type[0] == L'C') {
            p = wcstok_s(NULL, L"\t", &ctx);
            if(p && p[0]) {
                WCHAR* v = wcstok_s(NULL, L"\t", &ctx);
                if(v) {
                    day.combos[p] = (DWORD)wcstoul(v, NULL, 10);
                }
            }
        }
    }

    fclose(f);
    return days;
}

static int parseShardMonth(LPCWSTR name) {
    // typelens.YYYY-MM.stats
    static const WCHAR prefix[] = L"typelens.";
    if(_wcsnicmp(name, prefix, 9) != 0) {
        return 0;
    }
    const WCHAR* p = name + 9;
    for(int i = 0; i < 4; i++) {
        if(p[i] < L'0' || p[i] > L'9') {
            return 0;
        }
    }
    if(p[4] != L'-' || p[5] < L'0' || p[5] > L'9' || p[6] < L'0' || p[6] > L'9') {
        return 0;
    }
    if(_wcsicmp(p + 7, L".stats") != 0) {
        return 0;
    }
    int year = (p[0] - L'0') * 1000 + (p[1] - L'0') * 100
            + (p[2] - L'0') * 10 + (p[3] - L'0');
    int month = (p[5] - L'0') * 10 + (p[6] - L'0');
    if(month < 1 || month > 12) {
        return 0;
    }
    return year * 100 + month;
}

static void shardPath(int month, LPWSTR buf, int cch) {
    swprintf_s(buf, cch, L"%s\\typelens.%04d-%02d.stats",
            gDataDir, month / 100, month % 100);
}

static void legacyPath(LPWSTR buf, int cch) {
    swprintf_s(buf, cch, L"%s\\typelens.stats", gDataDir);
}

static void loadAllShards() {
    WCHAR pattern[MAX_PATH];
    swprintf_s(pattern, MAX_PATH, L"%s\\typelens.*.stats", gDataDir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if(h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        if(parseShardMonth(fd.cFileName) == 0) {
            continue;
        }
        WCHAR path[MAX_PATH];
        swprintf_s(path, MAX_PATH, L"%s\\%s", gDataDir, fd.cFileName);
        loadStatsFile(path);
    } while(FindNextFileW(h, &fd));
    FindClose(h);
}

// Older builds stored everything in a single typelens.stats file. Import it
// once, write monthly shards and keep the original next to them as .bak.
static void migrateLegacy() {
    WCHAR legacy[MAX_PATH];
    legacyPath(legacy, MAX_PATH);
    if(GetFileAttributesW(legacy) == INVALID_FILE_ATTRIBUTES) {
        return;
    }
    if(loadStatsFile(legacy) <= 0) {
        return;
    }
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ++it) {
        gDirtyMonths.insert(it->first / 100);
    }
    flushStats();
    WCHAR bak[MAX_PATH];
    swprintf_s(bak, MAX_PATH, L"%s.bak", legacy);
    MoveFileExW(legacy, bak, MOVEFILE_REPLACE_EXISTING);
}
BOOL statsInit(LPCWSTR iniPath) {
    gDataDir[0] = L'\0';
    gDays.clear();
    gDirtyMonths.clear();
    gDirty = FALSE;
    gLastChange = 0;
    gCurrentDate = 0;
    gLastKeyTick = 0;
    memset(gKeyDown, 0, sizeof(gKeyDown));

    if(iniPath && iniPath[0]) {
        WCHAR dir[MAX_PATH];
        wcscpy_s(dir, iniPath);
        WCHAR* slash = wcsrchr(dir, L'\\');
        if(slash) {
            slash[1] = L'\0';
        } else {
            dir[0] = L'\0';
        }
        size_t n = wcslen(dir);
        while(n > 3 && dir[n - 1] == L'\\') {
            dir[--n] = L'\0';
        }
        if(dir[0] && canWriteDir(dir)) {
            wcscpy_s(gDataDir, dir);
        }
    }
    if(!gDataDir[0]) {
        WCHAR appData[MAX_PATH];
        if(GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH) > 0) {
            WCHAR dir[MAX_PATH];
            swprintf_s(dir, L"%s\\TypeLens", appData);
            CreateDirectoryW(dir, NULL);
            if(canWriteDir(dir)) {
                wcscpy_s(gDataDir, dir);
            }
        }
    }
    if(gDataDir[0]) {
        loadAllShards();
        migrateLegacy();
        for(std::map<int, DayStat>::iterator it = gDays.begin();
                it != gDays.end(); ++it) {
            trimDayStats(it->second);
        }
        statsApplyRetention();
    }
    gLastFlush = GetTickCount();
    return gDataDir[0] != L'\0';
}
// Rewrites a single monthly shard; [begin, end) must all belong to `month`.
static BOOL writeShard(int month, std::map<int, DayStat>::iterator begin,
        std::map<int, DayStat>::iterator end) {
    WCHAR path[MAX_PATH];
    WCHAR tmp[MAX_PATH];
    shardPath(month, path, MAX_PATH);
    swprintf_s(tmp, MAX_PATH, L"%s.tmp", path);
    FILE *f = _wfopen(tmp, L"w, ccs=UTF-16LE");
    if(!f) {
        return FALSE;
    }
    fwprintf(f, L"V\t1\n");
    for(std::map<int, DayStat>::iterator it = begin; it != end; ++it) {
        WCHAR ds[16];
        dateString(it->first, ds, 16);
        DayStat &day = it->second;
        trimDayStats(day);
        fwprintf(f, L"D\t%s\t%u\t%u\t%u\t%u\n", ds,
                day.keys, day.mouse, day.wheel, day.activeMs);
        for(int vk = 0; vk < 256; vk++) {
            if(day.keyCounts[vk]) {
                fwprintf(f, L"K\t%s\t%02X\t%u\n", ds, vk, day.keyCounts[vk]);
            }
        }
        for(int h = 0; h < 24; h++) {
            if(day.hours[h]) {
                fwprintf(f, L"H\t%s\t%02d\t%u\n", ds, h, day.hours[h]);
            }
        }
        for(std::map<std::wstring, AppStat>::iterator ap = day.apps.begin();
                ap != day.apps.end(); ++ap) {
            fwprintf(f, L"A\t%s\t%s\t%u\t%u\t%u\t%u\n", ds,
                    ap->first.c_str(), ap->second.keys, ap->second.mouse,
                    ap->second.wheel, ap->second.activeMs);
        }
        for(std::map<std::wstring, DWORD>::iterator cb = day.combos.begin();
                cb != day.combos.end(); ++cb) {
            fwprintf(f, L"C\t%s\t%s\t%u\n", ds, cb->first.c_str(), cb->second);
        }
    }
    if(fclose(f) != 0) {
        DeleteFileW(tmp);
        return FALSE;
    }
    if(!MoveFileExW(tmp, path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return FALSE;
    }
    return TRUE;
}

static void flushStats() {
    if(gDirtyMonths.empty()) {
        gDirty = FALSE;
        return;
    }
    if(gDataDir[0] == L'\0') {
        gDirtyMonths.clear();
        gDirty = FALSE;
        return;
    }

    std::set<int> monthsWithData;
    BOOL ok = TRUE;
    std::map<int, DayStat>::iterator it = gDays.begin();
    while(it != gDays.end()) {
        int month = it->first / 100;
        std::map<int, DayStat>::iterator next = it;
        while(next != gDays.end() && next->first / 100 == month) {
            ++next;
        }
        monthsWithData.insert(month);
        if(gDirtyMonths.count(month) && !writeShard(month, it, next)) {
            ok = FALSE;
        }
        it = next;
    }

    // Dirty months that no longer hold any day lose their shard file.
    for(std::set<int>::iterator m = gDirtyMonths.begin();
            m != gDirtyMonths.end(); ++m) {
        if(monthsWithData.count(*m)) {
            continue;
        }
        WCHAR path[MAX_PATH];
        WCHAR tmp[MAX_PATH];
        shardPath(*m, path, MAX_PATH);
        swprintf_s(tmp, MAX_PATH, L"%s.tmp", path);
        DeleteFileW(tmp);
        DeleteFileW(path);
    }

    if(ok) {
        gDirtyMonths.clear();
        gDirty = FALSE;
    }
    gLastFlush = GetTickCount();
}

// Flushes when the user has been idle for a short while, or every five minutes
// when typing is continuous. Idle detection keeps the last few keystrokes at
// risk for at most ~30 seconds while cutting steady-state disk writes.
void statsTick() {
    if(!gDirty) {
        return;
    }
    DWORD now = GetTickCount();
    if(gLastFlush == 0) {
        gLastFlush = now;
        return;
    }
    DWORD sinceFlush = now - gLastFlush;
    DWORD idle = now - gLastChange;
    if(sinceFlush >= 300000 || (idle >= 30000 && sinceFlush >= 5000)) {
        flushStats();
    }
}

void statsShutdown() {
    flushStats();
    gDays.clear();
    gDirtyMonths.clear();
    gDataDir[0] = L'\0';
}
static void commitClearedDays() {
    gDirty = TRUE;
    flushStats();
    gLastFlush = GetTickCount();
}
void statsClearRange(int range) {
    int first = 0, last = 0;
    rangeBounds(range, &first, &last);

    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ) {
        if(dayInRange(it->first, first, last)) {
            gDirtyMonths.insert(it->first / 100);
            it = gDays.erase(it);
        } else {
            ++it;
        }
    }
    memset(gKeyDown, 0, sizeof(gKeyDown));
    gLastKeyTick = 0;
    gCurrentDate = 0;
    commitClearedDays();
}

void statsClearBefore(int cutoffDate) {
    if(cutoffDate <= 0) {
        return;
    }
    BOOL changed = FALSE;
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ) {
        if(it->first < cutoffDate) {
            gDirtyMonths.insert(it->first / 100);
            it = gDays.erase(it);
            changed = TRUE;
        } else {
            ++it;
        }
    }
    if(changed) {
        commitClearedDays();
    }
}

int statsMonthsAgoDate(int months) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    int y = (int)now.wYear;
    int m = (int)now.wMonth - months;
    while(m <= 0) {
        m += 12;
        y--;
    }
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int d = (int)now.wDay;
    int maxD = mdays[m - 1];
    if(m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) {
        maxD = 29;
    }
    if(d > maxD) {
        d = maxD;
    }
    return y * 10000 + m * 100 + d;
}

void statsSetRetentionMonths(int months) {
    gRetentionMonths = (months < 0) ? 0 : months;
}

int statsGetRetentionMonths() {
    return gRetentionMonths;
}

void statsApplyRetention() {
    if(gRetentionMonths <= 0) {
        return;
    }
    int cutoff = statsMonthsAgoDate(gRetentionMonths);
    BOOL changed = FALSE;
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ) {
        if(it->first < cutoff) {
            gDirtyMonths.insert(it->first / 100);
            it = gDays.erase(it);
            changed = TRUE;
        } else {
            ++it;
        }
    }
    if(changed) {
        commitClearedDays();
    }
}

void statsClear() {
    statsClearRange(STATS_RANGE_ALL);
}

void statsSnapshot(int range, StatsSnapshot *out) {
    memset(out, 0, sizeof(*out));
    int first = 0, last = 0;
    rangeBounds(range, &first, &last);

    std::map<std::wstring, AppStat> apps;
    std::map<std::wstring, DWORD> combos;
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ++it) {
        if(!dayInRange(it->first, first, last)) {
            continue;
        }
        DayStat &day = it->second;
        out->keys += day.keys;
        out->mouse += day.mouse;
        out->wheel += day.wheel;
        out->activeMs += day.activeMs;
        for(int h = 0; h < 24; h++) {
            out->hours[h] += day.hours[h];
        }
        for(int vk = 0; vk < 256; vk++) {
            out->keyCounts[vk] += day.keyCounts[vk];
        }
        for(std::map<std::wstring, AppStat>::iterator ap = day.apps.begin();
                ap != day.apps.end(); ++ap) {
            AppStat &a = apps[ap->first];
            a.keys += ap->second.keys;
            a.mouse += ap->second.mouse;
            a.wheel += ap->second.wheel;
            a.activeMs += ap->second.activeMs;
        }
        for(std::map<std::wstring, DWORD>::iterator cb = day.combos.begin();
                cb != day.combos.end(); ++cb) {
            combos[cb->first] += cb->second;
        }
    }

    std::vector<std::pair<std::wstring, AppStat> > list(apps.begin(), apps.end());
    std::sort(list.begin(), list.end(),
            [](const std::pair<std::wstring, AppStat> &a,
               const std::pair<std::wstring, AppStat> &b) {
                if(a.second.keys != b.second.keys) {
                    return a.second.keys > b.second.keys;
                }
                if(a.second.mouse != b.second.mouse) {
                    return a.second.mouse > b.second.mouse;
                }
                return a.first < b.first;
            });
    int n = 0;
    for(size_t i = 0; i < list.size() && n < STATS_MAX_APPS; i++) {
        StatsAppEntry &e = out->apps[n++];
        wcsncpy_s(e.name, 64, list[i].first.c_str(), _TRUNCATE);
        e.keys = list[i].second.keys;
        e.mouse = list[i].second.mouse;
        e.wheel = list[i].second.wheel;
        e.activeMs = list[i].second.activeMs;
    }
    out->appCount = n;

    std::vector<std::pair<std::wstring, DWORD> > comboList(
            combos.begin(), combos.end());
    std::sort(comboList.begin(), comboList.end(),
            [](const std::pair<std::wstring, DWORD> &a,
               const std::pair<std::wstring, DWORD> &b) {
                if(a.second != b.second) {
                    return a.second > b.second;
                }
                return a.first < b.first;
            });
    int cn = 0;
    for(size_t i = 0; i < comboList.size() && cn < STATS_MAX_COMBOS; i++) {
        StatsComboEntry &e = out->combos[cn++];
        wcsncpy_s(e.combo, 64, comboList[i].first.c_str(), _TRUNCATE);
        e.count = comboList[i].second;
    }
    out->comboCount = cn;
}

// Fills up to max points for the trend chart. Ranges longer than max are
// bucketed so the caller always gets a bounded, evenly spaced series. For
// "all time" the series is clipped to the days that actually hold data.
int statsTrendSeries(int range, StatsDayPoint *out, int max) {
    if(!out || max <= 0) {
        return 0;
    }
    int first = 0, last = 0;
    trendBounds(range, &first, &last);
    if(first <= 0 || last < first) {
        return 0;
    }

    int span = 0;
    for(int d = first; ; d = shiftDate(d, 1)) {
        span++;
        if(d >= last || span > 10000) {
            break;
        }
    }
    if(span <= 0) {
        return 0;
    }

    int points = (span < max) ? span : max;
    int n = 0;
    for(int p = 0; p < points; p++) {
        int startOffset = (int)((LONGLONG)p * span / points);
        int endOffset = (int)((LONGLONG)(p + 1) * span / points) - 1;
        if(endOffset < startOffset) {
            endOffset = startOffset;
        }
        int startDate = (p == 0) ? first : shiftDate(first, startOffset);
        int endDate = shiftDate(first, endOffset);

        StatsDayPoint &point = out[n];
        memset(&point, 0, sizeof(point));
        point.date = startDate;
        for(std::map<int, DayStat>::iterator it = gDays.lower_bound(startDate);
                it != gDays.end() && it->first <= endDate; ++it) {
            point.keys += it->second.keys;
            point.mouse += it->second.mouse;
            point.wheel += it->second.wheel;
            point.activeMs += it->second.activeMs;
        }
        n++;
    }
    return n;
}

// Spreadsheet programs treat fields starting with =, +, -, @ or a control
// character as formulas. Prefix such values with an apostrophe so a process
// name can never turn into a formula when the CSV is opened in Excel.
static BOOL csvNeedsEscape(LPCWSTR s) {
    if(s == NULL || s[0] == L'\0') {
        return FALSE;
    }
    switch(s[0]) {
        case L'=':
        case L'+':
        case L'-':
        case L'@':
        case L'\t':
        case L'\r':
            return TRUE;
        default:
            return FALSE;
    }
}

static void csvField(LPCWSTR in, LPWSTR out, int cch) {
    WCHAR guarded[512];
    if(csvNeedsEscape(in)) {
        swprintf_s(guarded, L"'%s", in);
        in = guarded;
    }
    BOOL quote = (wcschr(in, L',') || wcschr(in, L'"')
            || wcschr(in, L'\n') || wcschr(in, L'\r'));
    if(!quote) {
        wcsncpy_s(out, cch, in, _TRUNCATE);
        return;
    }
    int pos = 0;
    if(cch < 4) {
        if(cch > 0) out[0] = L'\0';
        return;
    }
    out[pos++] = L'"';
    for(const WCHAR* p = in; *p && pos < cch - 3; p++) {
        if(*p == L'"') {
            out[pos++] = L'"';
        }
        out[pos++] = *p;
    }
    out[pos++] = L'"';
    out[pos] = L'\0';
}

static void writeUtf8(FILE *f, LPCWSTR s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if(n <= 1) {
        return;
    }
    std::vector<char> buf(n);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, &buf[0], n, NULL, NULL);
    fwrite(&buf[0], 1, (size_t)n - 1, f);
}

static double wpmFor(DWORD keys, DWORD activeMs) {
    if(activeMs < 1000 || keys == 0) {
        return 0.0;
    }
    return (keys / 5.0) / (activeMs / 60000.0);
}

BOOL statsExportCsv(LPCWSTR basePath, int range) {
    int first = 0, last = 0;
    rangeBounds(range, &first, &last);
    WCHAR base[MAX_PATH];
    wcsncpy_s(base, basePath, _TRUNCATE);
    size_t len = wcslen(base);
    if(len > 4 && _wcsicmp(base + len - 4, L".csv") == 0) {
        base[len - 4] = L'\0';
    }

    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    WCHAR path[MAX_PATH];
    WCHAR line[1024];

    swprintf_s(path, L"%s_daily.csv", base);
    FILE *fd = _wfopen(path, L"wb");
    if(!fd) {
        return FALSE;
    }
    fwrite(bom, 1, 3, fd);
    writeUtf8(fd, L"date,keys,mouse,wheel,active_seconds,wpm\r\n");
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ++it) {
        if(!dayInRange(it->first, first, last)) {
            continue;
        }
        WCHAR ds[16];
        dateString(it->first, ds, 16);
        DayStat &day = it->second;
        swprintf_s(line, L"%s,%u,%u,%u,%u,%.1f\r\n", ds,
                day.keys, day.mouse, day.wheel, day.activeMs / 1000,
                wpmFor(day.keys, day.activeMs));
        writeUtf8(fd, line);
    }
    fclose(fd);

    swprintf_s(path, L"%s_keys.csv", base);
    FILE *fk = _wfopen(path, L"wb");
    if(!fk) {
        return FALSE;
    }
    fwrite(bom, 1, 3, fk);
    writeUtf8(fk, L"date,vk,key,count\r\n");
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ++it) {
        if(!dayInRange(it->first, first, last)) {
            continue;
        }
        WCHAR ds[16];
        dateString(it->first, ds, 16);
        DayStat &day = it->second;
        for(int vk = 0; vk < 256; vk++) {
            if(!day.keyCounts[vk]) {
                continue;
            }
            WCHAR name[64];
            WCHAR escaped[160];
            statsKeyName((UINT)vk, name, 64);
            csvField(name, escaped, 160);
            swprintf_s(line, L"%s,%02X,%s,%u\r\n", ds, vk, escaped, day.keyCounts[vk]);
            writeUtf8(fk, line);
        }
    }
    fclose(fk);

    swprintf_s(path, L"%s_combos.csv", base);
    FILE *fc = _wfopen(path, L"wb");
    if(!fc) {
        return FALSE;
    }
    fwrite(bom, 1, 3, fc);
    writeUtf8(fc, L"date,combo,count\r\n");
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ++it) {
        if(!dayInRange(it->first, first, last)) {
            continue;
        }
        WCHAR ds[16];
        dateString(it->first, ds, 16);
        DayStat &day = it->second;
        for(std::map<std::wstring, DWORD>::iterator cb = day.combos.begin();
                cb != day.combos.end(); ++cb) {
            WCHAR escaped[256];
            csvField(cb->first.c_str(), escaped, 256);
            swprintf_s(line, L"%s,%s,%u\r\n", ds, escaped, cb->second);
            writeUtf8(fc, line);
        }
    }
    fclose(fc);

    swprintf_s(path, L"%s_apps.csv", base);
    FILE *fa = _wfopen(path, L"wb");
    if(!fa) {
        return FALSE;
    }
    fwrite(bom, 1, 3, fa);
    writeUtf8(fa, L"date,app,keys,mouse,wheel,active_seconds,wpm\r\n");
    for(std::map<int, DayStat>::iterator it = gDays.begin(); it != gDays.end(); ++it) {
        if(!dayInRange(it->first, first, last)) {
            continue;
        }
        WCHAR ds[16];
        dateString(it->first, ds, 16);
        DayStat &day = it->second;
        for(std::map<std::wstring, AppStat>::iterator ap = day.apps.begin();
                ap != day.apps.end(); ++ap) {
            WCHAR escaped[256];
            csvField(ap->first.c_str(), escaped, 256);
            swprintf_s(line, L"%s,%s,%u,%u,%u,%u,%.1f\r\n", ds, escaped,
                    ap->second.keys, ap->second.mouse, ap->second.wheel,
                    ap->second.activeMs / 1000,
                    wpmFor(ap->second.keys, ap->second.activeMs));
            writeUtf8(fa, line);
        }
    }
    fclose(fa);
    return TRUE;
}

BOOL statsGetEnabled() {
    return gEnabled;
}

void statsSetEnabled(BOOL enabled) {
    gEnabled = enabled ? TRUE : FALSE;
}

BOOL statsGetByApp() {
    return gByApp;
}

void statsSetByApp(BOOL enabled) {
    gByApp = enabled ? TRUE : FALSE;
}

// Directory that holds the monthly shards (typelens.YYYY-MM.stats).
LPCWSTR statsDataPath() {
    return gDataDir;
}

// Formats the date span covered by a range, e.g. "2026-11-29" for today and
// "2026-11-23 ~ 2026-11-29" for this week.
void statsRangeLabel(int range, LPWSTR buf, int cch) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    int today = dateKey(now);
    int start = 0;
    if(range == STATS_RANGE_TODAY) {
        start = today;
    } else if(range == STATS_RANGE_WEEK) {
        int daysSinceMonday = (now.wDayOfWeek == 0) ? 6 : now.wDayOfWeek - 1;
        start = shiftDate(today, -daysSinceMonday);
    } else if(range == STATS_RANGE_MONTH) {
        start = (int)now.wYear * 10000 + (int)now.wMonth * 100 + 1;
    } else {
        for(std::map<int, DayStat>::iterator it = gDays.begin();
                it != gDays.end(); ++it) {
            if(!start || it->first < start) {
                start = it->first;
            }
        }
    }
    if(start == 0) {
        if(cch > 0) {
            buf[0] = L'\0';
        }
        return;
    }
    if(start == today) {
        dateString(today, buf, cch);
        return;
    }
    WCHAR s[16], t[16];
    dateString(start, s, 16);
    dateString(today, t, 16);
    swprintf_s(buf, cch, L"%s ~ %s", s, t);
}

// Span actually covered by the trend chart, e.g. "2026-11-23 ~ 2026-11-29".
void statsTrendLabel(int range, LPWSTR buf, int cch) {
    if(!buf || cch <= 0) {
        return;
    }
    buf[0] = L'\0';
    int first = 0, last = 0;
    trendBounds(range, &first, &last);
    if(first <= 0 || last < first) {
        return;
    }
    WCHAR s[16];
    dateString(first, s, 16);
    if(first == last) {
        wcsncpy_s(buf, (size_t)cch, s, _TRUNCATE);
        return;
    }
    WCHAR t[16];
    dateString(last, t, 16);
    swprintf_s(buf, (size_t)cch, L"%s ~ %s", s, t);
}

static void resolveKeyName(UINT vk, LPWSTR buf, int cch) {
    LPCWSTR name = NULL;
    switch(vk) {
        case VK_ESCAPE: name = L"Esc"; break;
        case VK_TAB: name = L"Tab"; break;
        case VK_CAPITAL: name = L"Caps Lock"; break;
        case VK_SHIFT: name = L"Shift"; break;
        case VK_LSHIFT: name = L"LShift"; break;
        case VK_RSHIFT: name = L"RShift"; break;
        case VK_CONTROL: name = L"Ctrl"; break;
        case VK_LCONTROL: name = L"LCtrl"; break;
        case VK_RCONTROL: name = L"RCtrl"; break;
        case VK_MENU: name = L"Alt"; break;
        case VK_LMENU: name = L"LAlt"; break;
        case VK_RMENU: name = L"RAlt"; break;
        case VK_LWIN: name = L"LWin"; break;
        case VK_RWIN: name = L"RWin"; break;
        case VK_APPS: name = L"Menu"; break;
        case VK_SPACE: name = L"Space"; break;
        case VK_RETURN: name = L"Enter"; break;
        case VK_BACK: name = L"Backspace"; break;
        case VK_INSERT: name = L"Insert"; break;
        case VK_DELETE: name = L"Delete"; break;
        case VK_HOME: name = L"Home"; break;
        case VK_END: name = L"End"; break;
        case VK_PRIOR: name = L"Page Up"; break;
        case VK_NEXT: name = L"Page Down"; break;
        case VK_LEFT: name = L"Left"; break;
        case VK_RIGHT: name = L"Right"; break;
        case VK_UP: name = L"Up"; break;
        case VK_DOWN: name = L"Down"; break;
        case VK_SNAPSHOT: name = L"Print Screen"; break;
        case VK_SCROLL: name = L"Scroll Lock"; break;
        case VK_PAUSE: name = L"Pause"; break;
        case VK_NUMLOCK: name = L"Num Lock"; break;
        case VK_DIVIDE: name = L"Numpad /"; break;
        case VK_MULTIPLY: name = L"Numpad *"; break;
        case VK_SUBTRACT: name = L"Numpad -"; break;
        case VK_ADD: name = L"Numpad +"; break;
        case VK_DECIMAL: name = L"Numpad ."; break;
        case VK_NUMPAD0: name = L"Numpad 0"; break;
        case VK_NUMPAD1: name = L"Numpad 1"; break;
        case VK_NUMPAD2: name = L"Numpad 2"; break;
        case VK_NUMPAD3: name = L"Numpad 3"; break;
        case VK_NUMPAD4: name = L"Numpad 4"; break;
        case VK_NUMPAD5: name = L"Numpad 5"; break;
        case VK_NUMPAD6: name = L"Numpad 6"; break;
        case VK_NUMPAD7: name = L"Numpad 7"; break;
        case VK_NUMPAD8: name = L"Numpad 8"; break;
        case VK_NUMPAD9: name = L"Numpad 9"; break;
        default: break;
    }
    if(name) {
        wcsncpy_s(buf, cch, name, _TRUNCATE);
        return;
    }
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LONG lParam = (LONG)(sc << 16);
    if(GetKeyNameTextW(lParam, buf, cch) > 0) {
        return;
    }
    swprintf_s(buf, cch, L"VK 0x%02X", vk);
}

void statsKeyName(UINT vk, LPWSTR buf, int cch) {
    if(cch <= 0) {
        return;
    }
    if(vk < 256) {
        KeyNameCacheEntry &e = gKeyNames[vk];
        if(!e.valid) {
            resolveKeyName(vk, e.name, 64);
            e.valid = TRUE;
        }
        wcsncpy_s(buf, cch, e.name, _TRUNCATE);
        return;
    }
    resolveKeyName(vk, buf, cch);
}
