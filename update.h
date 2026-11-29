#pragma once
#include <windows.h>

// Sent to the main window when a check finds a newer release.
#define WM_APP_UPDATE_AVAILABLE (WM_APP + 21)
// Sent to the main window whenever the check state changes (any window).
#define WM_APP_UPDATE_STATE (WM_APP + 22)

enum {
    UPDATE_STATE_IDLE = 0,
    UPDATE_STATE_CHECKING = 1,
    UPDATE_STATE_UP_TO_DATE = 2,
    UPDATE_STATE_AVAILABLE = 3,
    UPDATE_STATE_ERROR = 4
};

void updateInit(HWND notifyWnd, LPCWSTR iniPath);
void updateShutdown();
void updateTick();

// Starts a background check. Returns FALSE when a check is already running.
BOOL updateCheckAsync(BOOL manual);

// Copies the latest version / last error and returns the current state.
int updateGetState(LPWSTR version, int versionCch, LPWSTR error, int errorCch);

// Automatic update: check at the chosen interval and install new releases
// without asking. Off by default.
BOOL updateGetAutoUpdate();
void updateSetAutoUpdate(BOOL enabled);

// Interval between automatic checks, in days (1, 3, 7 or 30).
int updateGetFrequencyDays();
void updateSetFrequencyDays(int days);

void updateSetSkipVersion(LPCWSTR version);

// True when the exe lives under %LOCALAPPDATA%\Programs\TypeLens, i.e. it was
// installed by the setup package and can be replaced by the installer.
BOOL updateIsInstalledCopy();

void updateOpenReleasePage(LPCWSTR version);

// Downloads the installer for version, verifies its SHA256 against the
// release's SHA256SUMS.txt and copies the setup path to setupPath. Shows a
// progress dialog owned by owner.
BOOL updateDownloadInstaller(HWND owner, LPCWSTR version,
        LPWSTR setupPath, int setupCch);

// Compares dotted versions; returns > 0 when a is newer than b.
int updateCompareVersions(LPCWSTR a, LPCWSTR b);
