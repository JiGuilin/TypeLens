// GitHub release update checker and installer.
#define _CRT_SECURE_NO_WARNINGS
#include "update.h"
#include "typelens_version.h"

#include <commctrl.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")

#define UPDATE_SECTION L"KeyCastOW"
#define DEFAULT_FREQUENCY_DAYS 7

struct UpdateDownloadJob {
    WCHAR version[32];
    WCHAR setupPath[MAX_PATH];
    WCHAR error[256];
    volatile LONG cancel;
    volatile LONG finished;
    BOOL ok;
    HWND dialog;
    HANDLE thread;
};

static CRITICAL_SECTION gLock;
static BOOL gLockReady = FALSE;
static HWND gNotifyWnd = NULL;
static WCHAR gIniPath[MAX_PATH] = L"";
static WCHAR gUserAgent[64] = L"TypeLens";
static WCHAR gCurrentVersion[32] = L"";
static WCHAR gLatestVersion[32] = L"";
static WCHAR gLastError[256] = L"";
static WCHAR gSkippedVersion[32] = L"";
static volatile LONG gState = UPDATE_STATE_IDLE;
static volatile LONG gChecking = 0;
static DWORD gLastCheck = 0;
static DWORD gLastTick = 0;
static BOOL gAutoUpdate = FALSE;
static int gFrequencyDays = DEFAULT_FREQUENCY_DAYS;
static BOOL gManualCheck = FALSE;

static void writeSetting(LPCWSTR name, DWORD value) {
    WCHAR buf[32];
    swprintf_s(buf, L"%u", value);
    WritePrivateProfileStringW(UPDATE_SECTION, name, buf, gIniPath);
}

static void loadSettings() {
    gAutoUpdate = GetPrivateProfileIntW(UPDATE_SECTION, L"updateAuto", 0, gIniPath)
            ? TRUE : FALSE;
    gFrequencyDays = GetPrivateProfileIntW(UPDATE_SECTION,
            L"updateFrequencyDays", DEFAULT_FREQUENCY_DAYS, gIniPath);
    if(gFrequencyDays != 1 && gFrequencyDays != 3 && gFrequencyDays != 7
            && gFrequencyDays != 30) {
        gFrequencyDays = DEFAULT_FREQUENCY_DAYS;
    }
    gLastCheck = (DWORD)GetPrivateProfileIntW(UPDATE_SECTION,
            L"updateLastCheck", 0, gIniPath);
    GetPrivateProfileStringW(UPDATE_SECTION, L"updateSkipVersion", L"",
            gSkippedVersion, 32, gIniPath);
}

void updateInit(HWND notifyWnd, LPCWSTR iniPath) {
    if(!gLockReady) {
        InitializeCriticalSection(&gLock);
        gLockReady = TRUE;
    }
    gNotifyWnd = notifyWnd;
    wcscpy_s(gIniPath, iniPath ? iniPath : L"");
    swprintf_s(gUserAgent, L"TypeLens/%hs", TYPELENS_VERSION_STRING);
    swprintf_s(gCurrentVersion, L"%hs", TYPELENS_VERSION_STRING);
    loadSettings();
    gState = UPDATE_STATE_IDLE;
}

void updateShutdown() {
    gNotifyWnd = NULL;
}

BOOL updateGetAutoUpdate() {
    return gAutoUpdate;
}

void updateSetAutoUpdate(BOOL enabled) {
    gAutoUpdate = enabled ? TRUE : FALSE;
    writeSetting(L"updateAuto", gAutoUpdate ? 1 : 0);
    if(gAutoUpdate) {
        // Check shortly after the user turns it on.
        gLastCheck = 0;
    }
}

int updateGetFrequencyDays() {
    return gFrequencyDays;
}

void updateSetFrequencyDays(int days) {
    if(days != 1 && days != 3 && days != 7 && days != 30) {
        days = DEFAULT_FREQUENCY_DAYS;
    }
    gFrequencyDays = days;
    writeSetting(L"updateFrequencyDays", (DWORD)days);
}

void updateSetSkipVersion(LPCWSTR version) {
    wcsncpy_s(gSkippedVersion, version ? version : L"", _TRUNCATE);
    WritePrivateProfileStringW(UPDATE_SECTION, L"updateSkipVersion",
            gSkippedVersion, gIniPath);
}

static void parseVersion(LPCWSTR s, int out[3]) {
    if(!s) {
        return;
    }
    while(*s == L' ' || *s == L'v' || *s == L'V') {
        s++;
    }
    swscanf_s(s, L"%d.%d.%d", &out[0], &out[1], &out[2]);
}

int updateCompareVersions(LPCWSTR a, LPCWSTR b) {
    int va[3] = {0, 0, 0};
    int vb[3] = {0, 0, 0};
    parseVersion(a, va);
    parseVersion(b, vb);
    for(int i = 0; i < 3; i++) {
        if(va[i] != vb[i]) {
            return va[i] > vb[i] ? 1 : -1;
        }
    }
    return 0;
}

BOOL updateIsInstalledCopy() {
    WCHAR exe[MAX_PATH];
    if(!GetModuleFileNameW(NULL, exe, MAX_PATH)) {
        return FALSE;
    }
    WCHAR appData[MAX_PATH];
    if(!GetEnvironmentVariableW(L"LOCALAPPDATA", appData, MAX_PATH)) {
        return FALSE;
    }
    WCHAR prefix[MAX_PATH];
    swprintf_s(prefix, L"%s\\Programs\\TypeLens\\", appData);
    return _wcsnicmp(exe, prefix, wcslen(prefix)) == 0;
}

void updateOpenReleasePage(LPCWSTR version) {
    WCHAR url[256];
    if(version && version[0]) {
        swprintf_s(url,
                L"https://github.com/JiGuilin/TypeLens/releases/tag/v%s", version);
    } else {
        wcscpy_s(url, L"https://github.com/JiGuilin/TypeLens/releases/latest");
    }
    ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
}

static void setNetError(WCHAR* error, int cch, LPCWSTR what, DWORD code) {
    if(code) {
        swprintf_s(error, cch, L"%s（错误 %lu）", what, code);
    } else {
        wcsncpy_s(error, cch, what, _TRUNCATE);
    }
}

// GETs an HTTPS resource. When body is non-null the response is collected;
// when destFile is non-null the response is written to that file.
static BOOL httpGet(const WCHAR* host, const WCHAR* path, std::string* body,
        LPCWSTR destFile, volatile LONG* cancel, WCHAR* error, int errCch) {
    HINTERNET session = NULL;
    HINTERNET connect = NULL;
    HINTERNET request = NULL;
    HANDLE file = INVALID_HANDLE_VALUE;
    BOOL ok = FALSE;
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WCHAR headers[256];
    DWORD status = 0;
    DWORD len = sizeof(status);

    session = WinHttpOpen(gUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if(!session) {
        setNetError(error, errCch, L"无法初始化网络连接", GetLastError());
        goto done;
    }
    WinHttpSetTimeouts(session, 10000, 10000, 30000, 30000);

    connect = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if(!connect) {
        setNetError(error, errCch, L"无法连接更新服务器", GetLastError());
        goto done;
    }

    request = WinHttpOpenRequest(connect, L"GET", path, NULL,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if(!request) {
        setNetError(error, errCch, L"无法创建更新请求", GetLastError());
        goto done;
    }

    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy,
            sizeof(policy));

    swprintf_s(headers,
            L"User-Agent: %s\r\nAccept: application/vnd.github+json\r\n",
            gUserAgent);
    WinHttpAddRequestHeaders(request, headers, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);

    if(!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        setNetError(error, errCch, L"发送更新请求失败", GetLastError());
        goto done;
    }
    if(!WinHttpReceiveResponse(request, NULL)) {
        setNetError(error, errCch, L"接收更新数据失败", GetLastError());
        goto done;
    }

    if(!WinHttpQueryHeaders(request,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &len,
            WINHTTP_NO_HEADER_INDEX)) {
        setNetError(error, errCch, L"无法读取服务器响应", GetLastError());
        goto done;
    }
    if(status != 200) {
        swprintf_s(error, errCch, L"服务器返回 HTTP %lu", status);
        goto done;
    }

    if(destFile) {
        file = CreateFileW(destFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                FILE_ATTRIBUTE_NORMAL, NULL);
        if(file == INVALID_HANDLE_VALUE) {
            setNetError(error, errCch, L"无法写入更新文件", GetLastError());
            goto done;
        }
    }

    for(;;) {
        DWORD avail = 0;
        if(!WinHttpQueryDataAvailable(request, &avail)) {
            setNetError(error, errCch, L"读取更新数据失败", GetLastError());
            goto done;
        }
        if(avail == 0) {
            ok = TRUE;
            break;
        }
        std::vector<char> buf(avail);
        DWORD read = 0;
        if(!WinHttpReadData(request, buf.data(), avail, &read)) {
            setNetError(error, errCch, L"读取更新数据失败", GetLastError());
            goto done;
        }
        if(read == 0) {
            ok = TRUE;
            break;
        }
        if(cancel && InterlockedCompareExchange(cancel, 0, 0)) {
            wcsncpy_s(error, errCch, L"已取消更新", _TRUNCATE);
            goto done;
        }
        if(body) {
            body->append(buf.data(), read);
        }
        if(file != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            if(!WriteFile(file, buf.data(), read, &written, NULL)
                    || written != read) {
                setNetError(error, errCch, L"写入更新文件失败", GetLastError());
                goto done;
            }
        }
    }

done:
    if(file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    if(request) {
        WinHttpCloseHandle(request);
    }
    if(connect) {
        WinHttpCloseHandle(connect);
    }
    if(session) {
        WinHttpCloseHandle(session);
    }
    return ok;
}

static BOOL parseLatestVersion(const std::string& json, WCHAR* version, int cch) {
    static const char key[] = "\"tag_name\":\"";
    size_t pos = json.find(key);
    if(pos == std::string::npos) {
        return FALSE;
    }
    pos += sizeof(key) - 1;
    size_t end = json.find('"', pos);
    if(end == std::string::npos) {
        return FALSE;
    }
    std::string tag = json.substr(pos, end - pos);
    const char* s = tag.c_str();
    if(s[0] == 'v' || s[0] == 'V') {
        s++;
    }
    if(!s[0]) {
        return FALSE;
    }
    MultiByteToWideChar(CP_UTF8, 0, s, -1, version, cch);
    return version[0] != L'\0';
}

static DWORD WINAPI checkThread(LPVOID) {
    std::string json;
    WCHAR error[256] = L"";
    BOOL ok = httpGet(L"api.github.com",
            L"/repos/JiGuilin/TypeLens/releases/latest", &json, NULL, NULL,
            error, 256);
    WCHAR latest[32] = L"";
    if(ok) {
        ok = parseLatestVersion(json, latest, 32);
        if(!ok) {
            wcsncpy_s(error, L"无法解析 GitHub 返回的数据", _TRUNCATE);
        }
    }

    int cmp = 0;
    if(ok) {
        cmp = updateCompareVersions(latest, gCurrentVersion);
    }

    EnterCriticalSection(&gLock);
    if(ok) {
        wcscpy_s(gLatestVersion, latest);
        gLastError[0] = L'\0';
        gLastCheck = (DWORD)time(NULL);
        gState = (cmp > 0) ? UPDATE_STATE_AVAILABLE : UPDATE_STATE_UP_TO_DATE;
    } else {
        wcsncpy_s(gLastError, error, _TRUNCATE);
        gState = UPDATE_STATE_ERROR;
    }
    LeaveCriticalSection(&gLock);

    if(ok) {
        writeSetting(L"updateLastCheck", gLastCheck);
    }
    InterlockedExchange(&gChecking, 0);
    if(gNotifyWnd) {
        PostMessageW(gNotifyWnd, WM_APP_UPDATE_STATE, 0, 0);
    }

    if(ok && cmp > 0) {
        BOOL notify = gManualCheck || gAutoUpdate;
        if(!gManualCheck && !wcscmp(latest, gSkippedVersion)) {
            notify = FALSE;
        }
        if(notify && gNotifyWnd) {
            PostMessageW(gNotifyWnd, WM_APP_UPDATE_AVAILABLE, 0, 0);
        }
    }
    return 0;
}

BOOL updateCheckAsync(BOOL manual) {
    if(InterlockedCompareExchange(&gChecking, 1, 0) != 0) {
        return FALSE;
    }
    gManualCheck = manual;
    EnterCriticalSection(&gLock);
    gState = UPDATE_STATE_CHECKING;
    gLastError[0] = L'\0';
    LeaveCriticalSection(&gLock);

    if(gNotifyWnd) {
        PostMessageW(gNotifyWnd, WM_APP_UPDATE_STATE, 0, 0);
    }
    HANDLE h = CreateThread(NULL, 0, checkThread, NULL, 0, NULL);
    if(!h) {
        InterlockedExchange(&gChecking, 0);
        EnterCriticalSection(&gLock);
        gState = UPDATE_STATE_ERROR;
        wcsncpy_s(gLastError, L"无法启动更新检查线程", _TRUNCATE);
        LeaveCriticalSection(&gLock);
        return FALSE;
    }
    CloseHandle(h);
    return TRUE;
}

int updateGetState(LPWSTR version, int versionCch, LPWSTR error, int errorCch) {
    EnterCriticalSection(&gLock);
    int state = (int)gState;
    if(version && versionCch > 0) {
        wcsncpy_s(version, versionCch, gLatestVersion, _TRUNCATE);
    }
    if(error && errorCch > 0) {
        wcsncpy_s(error, errorCch, gLastError, _TRUNCATE);
    }
    LeaveCriticalSection(&gLock);
    return state;
}

void updateTick() {
    if(!gAutoUpdate) {
        return;
    }
    if(InterlockedCompareExchange(&gChecking, 0, 0)) {
        return;
    }
    DWORD now = GetTickCount();
    if(gLastTick != 0 && now - gLastTick < 60000) {
        return;
    }
    gLastTick = now;
    DWORD freq = (DWORD)gFrequencyDays * 24u * 60u * 60u;
    DWORD nowSec = (DWORD)time(NULL);
    if(gLastCheck != 0 && nowSec - gLastCheck < freq) {
        return;
    }
    updateCheckAsync(FALSE);
}

static BOOL sha256File(LPCWSTR path, WCHAR out[65]) {
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    DWORD objLen = 0, hashLen = 0, cb = 0;
    BOOL ok = FALSE;
    HANDLE file = INVALID_HANDLE_VALUE;
    std::vector<UCHAR> obj, digest;
    std::vector<BYTE> buf(64 * 1024);

    if(!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg,
            BCRYPT_SHA256_ALGORITHM, NULL, 0))) {
        goto done;
    }
    if(!BCRYPT_SUCCESS(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH,
            (PUCHAR)&objLen, sizeof(objLen), &cb, 0))) {
        goto done;
    }
    if(!BCRYPT_SUCCESS(BCryptGetProperty(alg, BCRYPT_HASH_LENGTH,
            (PUCHAR)&hashLen, sizeof(hashLen), &cb, 0))) {
        goto done;
    }
    obj.resize(objLen);
    digest.resize(hashLen);
    if(!BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, obj.data(), objLen,
            NULL, 0, 0))) {
        goto done;
    }
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if(file == INVALID_HANDLE_VALUE) {
        goto done;
    }
    for(;;) {
        DWORD read = 0;
        if(!ReadFile(file, buf.data(), (DWORD)buf.size(), &read, NULL)) {
            goto done;
        }
        if(read == 0) {
            break;
        }
        if(!BCRYPT_SUCCESS(BCryptHashData(hash, buf.data(), read, 0))) {
            goto done;
        }
    }
    if(!BCRYPT_SUCCESS(BCryptFinishHash(hash, digest.data(), hashLen, 0))) {
        goto done;
    }
    for(DWORD i = 0; i < hashLen; i++) {
        swprintf_s(out + i * 2, 3, L"%02x", digest[i]);
    }
    out[64] = L'\0';
    ok = TRUE;

done:
    if(file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
    }
    if(hash) {
        BCryptDestroyHash(hash);
    }
    if(alg) {
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return ok;
}

static BOOL findExpectedHash(const std::string& sums, LPCWSTR version,
        WCHAR out[65]) {
    char ver[32];
    WideCharToMultiByte(CP_ACP, 0, version, -1, ver, 32, NULL, NULL);
    std::string want = "TypeLens-Setup-";
    want += ver;
    want += ".exe";
    size_t pos = sums.find(want);
    if(pos == std::string::npos) {
        return FALSE;
    }
    size_t lineStart = sums.rfind('\n', pos);
    lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;
    if(pos - lineStart < 64) {
        return FALSE;
    }
    std::string hash = sums.substr(lineStart, 64);
    for(size_t i = 0; i < 64; i++) {
        char c = hash[i];
        if(!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
                || (c >= 'A' && c <= 'F'))) {
            return FALSE;
        }
    }
    MultiByteToWideChar(CP_ACP, 0, hash.c_str(), -1, out, 65);
    return TRUE;
}

static BOOL downloadAndVerify(UpdateDownloadJob* job) {
    WCHAR temp[MAX_PATH], dir[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    swprintf_s(dir, L"%sTypeLens-update", temp);
    CreateDirectoryW(dir, NULL);

    swprintf_s(job->setupPath, L"%s\\TypeLens-Setup-%s.exe",
            dir, job->version);
    WCHAR sumsPath[MAX_PATH];
    swprintf_s(sumsPath, L"%s\\SHA256SUMS.txt", dir);

    WCHAR path[512];
    swprintf_s(path,
            L"/JiGuilin/TypeLens/releases/download/v%s/TypeLens-Setup-%s.exe",
            job->version, job->version);
    if(!httpGet(L"github.com", path, NULL, job->setupPath, &job->cancel,
            job->error, 256)) {
        return FALSE;
    }

    swprintf_s(path,
            L"/JiGuilin/TypeLens/releases/download/v%s/SHA256SUMS.txt",
            job->version);
    std::string sums;
    if(!httpGet(L"github.com", path, &sums, NULL, &job->cancel,
            job->error, 256)) {
        return FALSE;
    }

    WCHAR expected[65] = L"";
    if(!findExpectedHash(sums, job->version, expected)) {
        wcsncpy_s(job->error, L"安装包的校验信息不完整", _TRUNCATE);
        return FALSE;
    }
    WCHAR actual[65] = L"";
    if(!sha256File(job->setupPath, actual)) {
        wcsncpy_s(job->error, L"无法计算安装包校验值", _TRUNCATE);
        return FALSE;
    }
    if(_wcsicmp(expected, actual) != 0) {
        wcsncpy_s(job->error, L"安装包校验失败，已取消更新", _TRUNCATE);
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI downloadThread(LPVOID param) {
    UpdateDownloadJob* job = (UpdateDownloadJob*)param;
    job->ok = downloadAndVerify(job);
    if(!job->ok) {
        DeleteFileW(job->setupPath);
    }
    InterlockedExchange(&job->finished, 1);
    if(job->dialog) {
        PostMessageW(job->dialog, TDM_CLICK_BUTTON, IDCANCEL, 0);
    }
    return 0;
}

static HRESULT CALLBACK downloadCallback(HWND hwnd, UINT msg, WPARAM wParam,
        LPARAM lParam, LONG_PTR ref) {
    UpdateDownloadJob* job = (UpdateDownloadJob*)ref;
    (void)lParam;
    switch(msg) {
        case TDN_CREATED:
            job->dialog = hwnd;
            SendMessageW(hwnd, TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 0);
            job->thread = CreateThread(NULL, 0, downloadThread, job, 0, NULL);
            if(!job->thread) {
                wcsncpy_s(job->error, L"无法启动下载线程", _TRUNCATE);
                InterlockedExchange(&job->finished, 1);
                PostMessageW(hwnd, TDM_CLICK_BUTTON, IDCANCEL, 0);
            }
            break;
        case TDN_BUTTON_CLICKED:
            if(wParam == IDCANCEL) {
                if(InterlockedCompareExchange(&job->finished, 0, 0)) {
                    return S_OK;
                }
                InterlockedExchange(&job->cancel, 1);
                SendMessageW(hwnd, TDM_SET_ELEMENT_TEXT,
                        TDE_MAIN_INSTRUCTION, (LPARAM)L"正在取消更新...");
                return S_FALSE;
            }
            break;
    }
    return S_OK;
}

BOOL updateDownloadInstaller(HWND owner, LPCWSTR version,
        LPWSTR setupPath, int setupCch) {
    if(!version || !version[0] || !setupPath || setupCch <= 0) {
        return FALSE;
    }
    UpdateDownloadJob job;
    ZeroMemory(&job, sizeof(job));
    wcscpy_s(job.version, version);

    TASKDIALOG_BUTTON buttons[1] = { {IDCANCEL, L"取消"} };
    TASKDIALOGCONFIG cfg;
    ZeroMemory(&cfg, sizeof(cfg));
    cfg.cbSize = sizeof(cfg);
    cfg.hwndParent = owner;
    cfg.dwFlags = TDF_SHOW_PROGRESS_BAR | TDF_ALLOW_DIALOG_CANCELLATION;
    cfg.pszWindowTitle = L"TypeLens 更新";
    cfg.pszMainInstruction = L"正在下载更新";
    cfg.pszContent = L"正在从 GitHub 下载并校验安装包，完成后会自动安装。";
    cfg.pButtons = buttons;
    cfg.cButtons = 1;
    cfg.nDefaultButton = IDCANCEL;
    cfg.pfCallback = downloadCallback;
    cfg.lpCallbackData = (LONG_PTR)&job;

    int button = IDCANCEL;
    TaskDialogIndirect(&cfg, &button, NULL, NULL);

    if(job.thread) {
        WaitForSingleObject(job.thread, 60000);
        CloseHandle(job.thread);
    }
    if(job.ok) {
        wcsncpy_s(setupPath, setupCch, job.setupPath, _TRUNCATE);
        return TRUE;
    }
    if(!InterlockedCompareExchange(&job.cancel, 0, 0) && job.error[0]) {
        MessageBoxW(owner, job.error, L"TypeLens 更新",
                MB_OK | MB_ICONWARNING);
    }
    return FALSE;
}
