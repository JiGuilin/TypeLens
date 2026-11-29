// Storage regression tests for the statistics engine. They exercise the
// monthly shards, legacy migration, retention, clearing and the per-day entry
// caps without starting the full application.
//
// Build and run with tests\run-storage-test.bat (also used by CI).

#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include <string>
#include <vector>

#include "stats.h"

static int gFailures = 0;

static void check(BOOL ok, const char *what) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if(!ok) {
        gFailures++;
    }
}

static void dateDaysAgo(int days, LPWSTR buf, int cch) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    u.QuadPart -= (LONGLONG)days * 24LL * 60LL * 60LL * 10000000LL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    FileTimeToSystemTime(&ft, &st);
    swprintf_s(buf, cch, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
}

static void shardNameForDate(LPCWSTR date, LPWSTR buf, int cch) {
    // date is YYYY-MM-DD
    swprintf_s(buf, cch, L"typelens.%.7s.stats", date);
}

static std::wstring join(const std::wstring &dir, LPCWSTR name) {
    std::wstring p(dir);
    p += L"\\";
    p += name;
    return p;
}

static std::wstring iniFor(const std::wstring &dir) {
    std::wstring p(dir);
    p += L"\\typelens.ini";
    return p;
}

static void ensureDir(const std::wstring &dir) {
    CreateDirectoryW(dir.c_str(), NULL);
}

static BOOL removeTree(LPCWSTR path) {
    WIN32_FIND_DATAW fd;
    std::wstring pattern(path);
    pattern += L"\\*";
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if(h != INVALID_HANDLE_VALUE) {
        do {
            if(!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
                continue;
            }
            std::wstring child(path);
            child += L"\\";
            child += fd.cFileName;
            if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                removeTree(child.c_str());
            } else {
                DeleteFileW(child.c_str());
            }
        } while(FindNextFileW(h, &fd));
        FindClose(h);
    }
    return RemoveDirectoryW(path);
}

static BOOL writeUtf16Lines(const std::wstring &path,
        const std::vector<std::wstring> &lines) {
    FILE *f = _wfopen(path.c_str(), L"w, ccs=UTF-16LE");
    if(!f) {
        return FALSE;
    }
    for(size_t i = 0; i < lines.size(); i++) {
        fputws(lines[i].c_str(), f);
        fputws(L"\n", f);
    }
    return fclose(f) == 0;
}

static std::vector<std::wstring> readUtf16Lines(const std::wstring &path) {
    std::vector<std::wstring> out;
    FILE *f = _wfopen(path.c_str(), L"r, ccs=UTF-16LE");
    if(!f) {
        return out;
    }
    WCHAR line[2048];
    while(fgetws(line, 2048, f)) {
        size_t n = wcslen(line);
        while(n > 0 && (line[n-1] == L'\n' || line[n-1] == L'\r')) {
            line[--n] = L'\0';
        }
        out.push_back(std::wstring(line));
    }
    fclose(f);
    return out;
}

static int countLines(const std::wstring &path, WCHAR type,
        LPCWSTR contains) {
    std::vector<std::wstring> lines = readUtf16Lines(path);
    int n = 0;
    for(size_t i = 0; i < lines.size(); i++) {
        if(lines[i].size() >= 2 && lines[i][0] == type && lines[i][1] == L'\t'
                && (!contains || lines[i].find(contains) != std::wstring::npos)) {
            n++;
        }
    }
    return n;
}

static ULONGLONG fileStamp(const std::wstring &path) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if(!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    ULARGE_INTEGER u;
    u.LowPart = fad.ftLastWriteTime.dwLowDateTime;
    u.HighPart = fad.ftLastWriteTime.dwHighDateTime;
    return u.QuadPart;
}

static void pressKeys(int n) {
    for(int i = 0; i < n; i++) {
        statsOnKey(VK_F1, FALSE, FALSE);
        statsOnKey(VK_F1, TRUE, FALSE);
    }
}

static void caseMigration(const std::wstring &base) {
    printf("\n== migration ==\n");
    std::wstring dir = base + L"\\migrate";
    ensureDir(dir);
    WCHAR today[16], yesterday[16], old[16];
    dateDaysAgo(0, today, 16);
    dateDaysAgo(1, yesterday, 16);
    dateDaysAgo(100, old, 16);

    std::vector<std::wstring> lines;
    lines.push_back(L"V\t1");
    WCHAR line[512];
    swprintf_s(line, L"D\t%s\t5\t1\t0\t1000", today);
    lines.push_back(line);
    swprintf_s(line, L"D\t%s\t3\t0\t0\t500", yesterday);
    lines.push_back(line);
    swprintf_s(line, L"D\t%s\t7\t2\t1\t2000", old);
    lines.push_back(line);
    swprintf_s(line, L"K\t%s\t70\t5", today);
    lines.push_back(line);

    check(writeUtf16Lines(join(dir, L"typelens.stats"), lines), "legacy file written");

    std::wstring ini = iniFor(dir);
    check(statsInit(ini.c_str()), "statsInit succeeds");
    check(!wcscmp(statsDataPath(), dir.c_str()), "statsDataPath returns directory");
    check(GetFileAttributesW(join(dir, L"typelens.stats").c_str())
            == INVALID_FILE_ATTRIBUTES, "legacy file moved away");
    check(GetFileAttributesW(join(dir, L"typelens.stats.bak").c_str())
            != INVALID_FILE_ATTRIBUTES, "legacy backup kept");

    WCHAR shard[64];
    shardNameForDate(today, shard, 64);
    check(GetFileAttributesW(join(dir, shard).c_str()) != INVALID_FILE_ATTRIBUTES,
            "current month shard written");
    shardNameForDate(old, shard, 64);
    check(GetFileAttributesW(join(dir, shard).c_str()) != INVALID_FILE_ATTRIBUTES,
            "old month shard written");

    StatsSnapshot snap;
    statsSnapshot(STATS_RANGE_TODAY, &snap);
    check(snap.keys == 5, "today keys = 5");
    statsSnapshot(STATS_RANGE_ALL, &snap);
    check(snap.keys == 15, "all keys = 5 + 3 + 7");
    check(snap.keyCounts[VK_F1] == 5, "key counts loaded from shards");

    StatsDayPoint pts[64];
    int n = statsTrendSeries(STATS_RANGE_ALL, pts, 64);
    DWORD trendKeys = 0;
    for(int i = 0; i < n; i++) {
        trendKeys += pts[i].keys;
    }
    check(n > 0 && trendKeys == 15, "trend series sums all days");

    // A single-day range must still produce a line, not a lone dot.
    n = statsTrendSeries(STATS_RANGE_TODAY, pts, 64);
    check(n >= 2, "today range yields a drawable trend");
    check(n > 0 && pts[n - 1].keys == 5, "trend ends with today's keys");
    WCHAR span[64] = L"";
    statsTrendLabel(STATS_RANGE_TODAY, span, 64);
    check(span[0] != L'\0' && wcschr(span, L'~') != NULL,
            "today trend label shows the plotted span");
    statsShutdown();
}

static void caseShardIsolation(const std::wstring &base) {
    printf("\n== shard isolation ==\n");
    std::wstring dir = base + L"\\isolation";
    ensureDir(dir);
    std::wstring ini = iniFor(dir);

    check(statsInit(ini.c_str()), "first init");
    pressKeys(4);
    statsShutdown();

    WCHAR today[16], old[16], oldShard[64], todayShard[64];
    dateDaysAgo(0, today, 16);
    dateDaysAgo(100, old, 16);
    shardNameForDate(old, oldShard, 64);
    shardNameForDate(today, todayShard, 64);

    std::vector<std::wstring> lines;
    WCHAR line[512];
    lines.push_back(L"V\t1");
    swprintf_s(line, L"D\t%s\t42\t0\t0\t1000", old);
    lines.push_back(line);
    check(writeUtf16Lines(join(dir, oldShard), lines), "old shard written");
    ULONGLONG oldStamp = fileStamp(join(dir, oldShard));
    check(oldStamp != 0, "old shard has timestamp");
    Sleep(1100);

    check(statsInit(ini.c_str()), "second init");
    pressKeys(3);
    statsShutdown();

    check(fileStamp(join(dir, oldShard)) == oldStamp,
            "old shard was not rewritten");
    check(countLines(join(dir, oldShard), L'D', old) == 1,
            "old shard still holds its day");
    check(countLines(join(dir, todayShard), L'D', today) == 1,
            "today shard holds today");

    statsInit(ini.c_str());
    StatsSnapshot snap;
    statsSnapshot(STATS_RANGE_TODAY, &snap);
    check(snap.keys == 7, "today keys = 4 + 3 after reload");
    statsSnapshot(STATS_RANGE_ALL, &snap);
    check(snap.keys == 49, "all keys = 7 + 42");
    statsShutdown();
}

static void caseRetention(const std::wstring &base) {
    printf("\n== retention ==\n");
    std::wstring dir = base + L"\\retention";
    ensureDir(dir);
    WCHAR today[16], old[16], oldShard[64], todayShard[64];
    dateDaysAgo(0, today, 16);
    dateDaysAgo(100, old, 16);
    shardNameForDate(old, oldShard, 64);
    shardNameForDate(today, todayShard, 64);

    std::vector<std::wstring> lines;
    WCHAR line[512];
    lines.push_back(L"V\t1");
    swprintf_s(line, L"D\t%s\t9\t0\t0\t1000", old);
    lines.push_back(line);
    swprintf_s(line, L"D\t%s\t2\t0\t0\t1000", today);
    lines.push_back(line);
    check(writeUtf16Lines(join(dir, L"typelens.stats"), lines), "legacy file written");

    std::wstring ini = iniFor(dir);
    check(statsInit(ini.c_str()), "init");
    check(GetFileAttributesW(join(dir, oldShard).c_str()) != INVALID_FILE_ATTRIBUTES,
            "old shard exists before retention");

    statsSetRetentionMonths(2);
    statsApplyRetention();
    check(GetFileAttributesW(join(dir, oldShard).c_str())
            == INVALID_FILE_ATTRIBUTES, "old shard removed by retention");
    check(GetFileAttributesW(join(dir, todayShard).c_str()) != INVALID_FILE_ATTRIBUTES,
            "current shard kept by retention");

    StatsSnapshot snap;
    statsSnapshot(STATS_RANGE_ALL, &snap);
    check(snap.keys == 2, "only current data remains");
    statsSetRetentionMonths(0);
    statsShutdown();
}

static void caseClear(const std::wstring &base) {
    printf("\n== clear ==\n");
    std::wstring dir = base + L"\\clear";
    ensureDir(dir);
    std::wstring ini = iniFor(dir);

    check(statsInit(ini.c_str()), "init");
    pressKeys(2);
    statsShutdown();

    WCHAR today[16], shard[64];
    dateDaysAgo(0, today, 16);
    shardNameForDate(today, shard, 64);
    check(GetFileAttributesW(join(dir, shard).c_str()) != INVALID_FILE_ATTRIBUTES,
            "shard exists before clear");

    check(statsInit(ini.c_str()), "re-init");
    statsClear();
    check(GetFileAttributesW(join(dir, shard).c_str())
            == INVALID_FILE_ATTRIBUTES, "shard removed by statsClear");

    WIN32_FIND_DATAW fd;
    std::wstring pattern = dir + L"\\typelens.*.stats";
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    check(h == INVALID_HANDLE_VALUE, "no shard files left after clear");
    if(h != INVALID_HANDLE_VALUE) {
        FindClose(h);
    }
    statsShutdown();
}

static void caseEntryCaps(const std::wstring &base) {
    printf("\n== entry caps ==\n");
    std::wstring dir = base + L"\\caps";
    ensureDir(dir);
    WCHAR today[16], todayShard[64];
    dateDaysAgo(0, today, 16);
    shardNameForDate(today, todayShard, 64);

    std::vector<std::wstring> lines;
    WCHAR line[512];
    lines.push_back(L"V\t1");
    swprintf_s(line, L"D\t%s\t500\t0\t0\t1000", today);
    lines.push_back(line);
    for(int i = 0; i < 200; i++) {
        swprintf_s(line, L"A\t%s\tapp%03d.exe\t%d\t0\t0\t0", today, i, i);
        lines.push_back(line);
    }
    for(int i = 0; i < 300; i++) {
        swprintf_s(line, L"C\t%s\tCtrl+X%03d\t%d", today, i, i);
        lines.push_back(line);
    }
    check(writeUtf16Lines(join(dir, L"typelens.stats"), lines), "oversized legacy file written");

    std::wstring ini = iniFor(dir);
    check(statsInit(ini.c_str()), "init migrates and trims");
    statsShutdown();

    std::wstring shard = join(dir, todayShard);
    check(countLines(shard, L'A', NULL) <= STATS_DAY_MAX_APPS,
            "app rows capped in shard");
    check(countLines(shard, L'C', NULL) <= STATS_DAY_MAX_COMBOS,
            "combo rows capped in shard");
    check(countLines(shard, L'A', L"app199.exe") == 1,
            "busiest app kept");
    check(countLines(shard, L'A', L"app000.exe") == 0,
            "least busy app dropped");
    check(countLines(shard, L'C', L"Ctrl+X299") == 1,
            "busiest combo kept");

    check(statsInit(ini.c_str()), "reload capped shard");
    StatsSnapshot snap;
    statsSnapshot(STATS_RANGE_ALL, &snap);
    check(snap.appCount <= STATS_MAX_APPS, "snapshot app count within limit");
    check(snap.appCount > 0 && !wcscmp(snap.apps[0].name, L"app199.exe"),
            "snapshot ranks busiest app first");
    statsShutdown();
}

int main(void) {
    WCHAR temp[MAX_PATH];
    if(!GetTempPathW(MAX_PATH, temp)) {
        printf("FAIL: GetTempPathW\n");
        return 1;
    }
    std::wstring base(temp);
    base += L"typelens-stats-test";
    removeTree(base.c_str());
    ensureDir(base);

    WCHAR name[64];
    statsKeyName(VK_RETURN, name, 64);
    check(!wcscmp(name, L"Enter"), "statsKeyName returns Enter");
    statsKeyName(VK_RETURN, name, 64);
    check(!wcscmp(name, L"Enter"), "statsKeyName cached result matches");

    caseMigration(base);
    caseShardIsolation(base);
    caseRetention(base);
    caseClear(base);
    caseEntryCaps(base);

    removeTree(base.c_str());

    if(gFailures) {
        printf("\n%d check(s) FAILED\n", gFailures);
        return 1;
    }
    printf("\nall storage checks passed\n");
    return 0;
}