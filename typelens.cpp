// Copyright © 2014 Brook Hong. All Rights Reserved.
//

// msbuild /p:platform=win32 /p:Configuration=Release
// msbuild typelens.vcxproj /t:Clean
// rc typelens.rc && cl -DUNICODE -D_UNICODE typelens.cpp keylog.cpp typelens.res user32.lib shell32.lib gdi32.lib Comdlg32.lib comctl32.lib

#include <windows.h>
#include <windowsx.h>
#include <Commctrl.h>
#include <stdio.h>
#include <string.h>
#include <DbgHelp.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <psapi.h>
#include <winver.h>
#pragma comment(lib, "DbgHelp.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "version.lib")

#include <gdiplus.h>
using namespace Gdiplus;

#include <vector>
#include <algorithm>
#include <map>
#include <string>

#include "resource.h"
#include "lang.h"
#include "stats.h"
#include "update.h"
#include "timer.h"
CTimer showTimer;
CTimer previewTimer;

WCHAR iniFile[MAX_PATH];

#define MAXCHARS 4096
WCHAR textBuffer[MAXCHARS];
LPCWSTR textBufferEnd = textBuffer + MAXCHARS;

struct KeyLabel {
    RectF rect;
    WCHAR *text;
    DWORD length;
    DWORD reveal;
    int time;
    BOOL fade;
    // Cached MeasureString result for the currently visible substring. The
    // ticker redraws ~25 times per second, and remeasuring every chunk twice
    // per frame was one of the main costs of the 3D keycap effect.
    DWORD measuredLen;
    const Font *measuredFont;
    REAL measuredWidth, measuredHeight;
    KeyLabel() {
        text = textBuffer;
        length = 0;
        reveal = 0;
        measuredLen = (DWORD)-1;
        measuredFont = NULL;
        measuredWidth = 0;
        measuredHeight = 0;
    }
};

struct LabelSettings {
    DWORD keyStrokeDelay;
    DWORD lingerTime;
    DWORD fadeDuration;
    LOGFONT font;
    COLORREF bgColor, textColor, borderColor;
    DWORD bgOpacity, textOpacity, borderOpacity;
    int borderSize;
    int cornerSize;
};
LabelSettings labelSettings, previewLabelSettings;
DWORD labelSpacing;
BOOL visibleShift = FALSE;
BOOL visibleModifier = TRUE;
BOOL mouseCapturing = TRUE;
BOOL mouseCapturingMod = FALSE;
BOOL keyAutoRepeat = TRUE;
BOOL mergeMouseActions = TRUE;
// The hotkey only disables key display; the low-level keyboard hook stays
// installed so the tray lock indicators can keep tracking Caps/Num Lock.
BOOL displayEnabled = TRUE;
BOOL trayNumLockIcon = FALSE;
BOOL trayCapsLockIcon = FALSE;
BOOL autoStartEnabled = FALSE;
// Tracked from the low-level keyboard hook. GetAsyncKeyState's low bit is the
// "pressed since last poll" flag on modern Windows, not the toggle state, so
// the hook updates these flags as the physical lock keys are pressed.
BOOL capsLockOn = FALSE;
BOOL numLockOn = FALSE;
int alignment = 1;
BOOL onlyCommandKeys = FALSE;
BOOL positioning = FALSE;
BOOL draggableLabel = FALSE;

// Bottom ticker layout: a single line anchored above the taskbar. New text
// appears on the configured side and is revealed one character at a time.
#define TICKER_MARGIN        24
#define TICKER_BOTTOM_MARGIN 12
#define TICKER_TOP_MARGIN    12
BOOL tickerMode = TRUE;
REAL tickerLabelHeight = 0;
// Set when something other than the fade animation changed the ticker (new
// text, settings, font) so the next timer tick pushes a fresh frame.
BOOL tickerForceRedraw = TRUE;
static WCHAR *tickerAlloc = textBuffer;
// 0 = appears from the right (right-to-left), 1 = from the left (left-to-right)
int tickerDirection = 0;
// 0 = bottom of the screen, 1 = top of the screen
int tickerVertical = 0;
// width of the ticker as a percentage of the available screen width
int tickerWidthPercent = 100;

// 0 = text, 1..12 = keycap presets (see getTickerCapStyle)
int keyCapStyle = 0;
// apply the raised/bevel look to the non-3D presets as well
BOOL keyCap3D = TRUE;
// draw keycap text with the user's label font/weight/colour instead of the
// fixed keyboard legend font and preset text colours
BOOL keyCapUseLabelFont = FALSE;
// derived: non-zero means special keys / mouse actions are shown as icons
int keyIconStyle = 0;

// Key press sound effects. Sound packs live in <exe dir>\sound\<theme>\ with
// letter.wav / space.wav / enter.wav / backspace.wav / bell.wav.
BOOL soundEnabled = FALSE;
BOOL soundMuted = FALSE;
WCHAR soundThemeName[64] = L"Bird";
BOOL mouseSoundEnabled = FALSE;
WCHAR mouseSoundThemeName[64] = L"typewriter";
#define MAX_SOUND_THEMES 64
static WCHAR soundThemeList[MAX_SOUND_THEMES][64];
static int soundThemeListCount = 0;

UINT tcModifiers = MOD_ALT;
UINT tcKey = 0x42;      // 0x42 is 'b'
Color clearColor(0, 127, 127, 127);
#define BRANDINGMAX 256
WCHAR branding[BRANDINGMAX];
WCHAR comboChars[4];
POINT deskOrigin;

#define MAXLABELS 60
KeyLabel keyLabels[MAXLABELS];
DWORD maximumLines = 10;
DWORD labelCount = 0;
RECT desktopRect;
SIZE canvasSize;
POINT canvasOrigin;

#include "typelens.h"
#include "typelens_version.h"
#include "keylog.h"

WCHAR *szWinName = L"TypeLens";
HWND hMainWnd;
HWND hDlgSettings;
HWND hDlgStats;
RECT settingsDlgRect;
static void showStatsDialog();
static void refreshStatsWindow();
HWND hWndStamp;
HINSTANCE hInstance;
Graphics * gCanvas = NULL;
Font * fontPlus = NULL;
Font * iconFontPlus = NULL;
Font * legendFontPlus = NULL;

static const WCHAR* soundRootDir() {
    static WCHAR root[MAX_PATH] = L"";
    if(root[0] == L'\0') {
        WCHAR exe[MAX_PATH] = L"";
        DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if(n == 0 || n >= MAX_PATH) {
            return NULL;
        }
        WCHAR* slash = wcsrchr(exe, L'\\');
        if(slash) {
            *slash = L'\0';
        }
        swprintf_s(root, MAX_PATH, L"%s\\sound", exe);
    }
    return root;
}
static LPCWSTR soundDisplayName(LPCWSTR dir) {
    static const struct { LPCWSTR dir, name; } map[] = {
        {L"Bird", L"鸟鸣"}, {L"IncrediMail", L"邮件"}, {L"Kongfu", L"功夫"},
        {L"Machine", L"机械"}, {L"Music", L"音乐"}, {L"Nature", L"自然"},
        {L"QQ2", L"QQ"}, {L"Yahoo", L"雅虎"},
        {L"bubble", L"气泡"}, {L"typewriter", L"打字机"},
        {L"mechanical", L"机械键盘"}, {L"sword", L"刀剑"},
        {L"Cherry_G80_3000", L"Cherry G80-3000"},
        {L"Cherry_G80_3494", L"Cherry G80-3494"},
        {L"drum", L"架子鼓"}, {L"starwars", L"星球大战"},
        {L"piano", L"钢琴"}
    };
    for(size_t i = 0; i < sizeof(map)/sizeof(map[0]); i++) {
        if(_wcsicmp(dir, map[i].dir) == 0) {
            return map[i].name;
        }
    }
    return dir;
}
// Discovers sound packs (sub folders of <exe>\sound containing letter.wav) so
// users can drop in their own folder to extend the list.
static void scanSoundThemes() {
    soundThemeListCount = 0;
    const WCHAR* root = soundRootDir();
    if(!root) {
        return;
    }
    WCHAR pattern[MAX_PATH];
    swprintf_s(pattern, MAX_PATH, L"%s\\*", root);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if(h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if(!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            continue;
        }
        if(wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        WCHAR probe[MAX_PATH];
        swprintf_s(probe, MAX_PATH, L"%s\\%s\\scheme.ini", root, fd.cFileName);
        if(GetFileAttributesW(probe) == INVALID_FILE_ATTRIBUTES) {
            swprintf_s(probe, MAX_PATH, L"%s\\%s\\letter.wav", root, fd.cFileName);
            if(GetFileAttributesW(probe) == INVALID_FILE_ATTRIBUTES) {
                continue;
            }
        }
        wcscpy_s(soundThemeList[soundThemeListCount], fd.cFileName);
        soundThemeListCount++;
        if(soundThemeListCount >= MAX_SOUND_THEMES) {
            break;
        }
    } while(FindNextFileW(h, &fd));
    FindClose(h);
}
static int soundThemeIndex(LPCWSTR name) {
    for(int i = 0; i < soundThemeListCount; i++) {
        if(_wcsicmp(soundThemeList[i], name) == 0) {
            return i;
        }
    }
    return -1;
}
// A sound scheme is a folder with a set of letter samples plus dedicated
// space / enter / backspace / bell samples. Folders may contain a scheme.ini
// manifest; otherwise the old letter.wav / space.wav / ... convention is used.
#define SOUND_MAX_VARIANTS 40
#define SOUND_NAME_LEN     96
struct SoundScheme {
    WCHAR letters[SOUND_MAX_VARIANTS][SOUND_NAME_LEN];
    int letterCount;
    WCHAR space[SOUND_NAME_LEN];
    WCHAR enter[SOUND_NAME_LEN];
    WCHAR backspace[SOUND_NAME_LEN];
    WCHAR bell[SOUND_NAME_LEN];
};
static SoundScheme gScheme, gMouseScheme;
static WCHAR gSchemeDir[64] = L"", gMouseSchemeDir[64] = L"";

static unsigned soundRand() {
    static unsigned seed = 0;
    if(seed == 0) {
        seed = GetTickCount();
        if(seed == 0) {
            seed = 1;
        }
    }
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) & 0x7fff;
}
static void splitSoundList(LPWSTR list, WCHAR dest[][SOUND_NAME_LEN], int &count) {
    count = 0;
    WCHAR* ctx = NULL;
    WCHAR* tok = wcstok_s(list, L",;", &ctx);
    while(tok && count < SOUND_MAX_VARIANTS) {
        while(*tok == L' ' || *tok == L'\t') {
            tok++;
        }
        int n = (int)wcslen(tok);
        while(n > 0 && (tok[n-1] == L' ' || tok[n-1] == L'\t')) {
            tok[--n] = L'\0';
        }
        if(tok[0]) {
            wcscpy_s(dest[count], SOUND_NAME_LEN, tok);
            count++;
        }
        tok = wcstok_s(NULL, L",;", &ctx);
    }
}
static void loadSoundSchemeEx(LPCWSTR themeDir, SoundScheme &scheme, WCHAR *schemeDir) {
    if(!themeDir || !themeDir[0]) {
        return;
    }
    if(_wcsicmp(schemeDir, themeDir) == 0) {
        return;
    }
    wcscpy_s(schemeDir, 64, themeDir);
    memset(&scheme, 0, sizeof(scheme));
    const WCHAR* root = soundRootDir();
    if(!root) {
        return;
    }
    WCHAR ini[MAX_PATH];
    swprintf_s(ini, MAX_PATH, L"%s\\%s\\scheme.ini", root, themeDir);
    BOOL hasManifest = (GetFileAttributesW(ini) != INVALID_FILE_ATTRIBUTES);
    if(hasManifest) {
        WCHAR buf[4096];
        GetPrivateProfileString(L"Sound", L"letters", L"", buf, 4096, ini);
        if(!buf[0]) {
            GetPrivateProfileString(L"Sound", L"letter", L"", buf, 4096, ini);
        }
        splitSoundList(buf, scheme.letters, scheme.letterCount);
        GetPrivateProfileString(L"Sound", L"space", L"", scheme.space, SOUND_NAME_LEN, ini);
        GetPrivateProfileString(L"Sound", L"enter", L"", scheme.enter, SOUND_NAME_LEN, ini);
        GetPrivateProfileString(L"Sound", L"backspace", L"", scheme.backspace, SOUND_NAME_LEN, ini);
        GetPrivateProfileString(L"Sound", L"bell", L"", scheme.bell, SOUND_NAME_LEN, ini);
    }
    if(scheme.letterCount == 0) {
        wcscpy_s(scheme.letters[0], L"letter.wav");
        scheme.letterCount = 1;
    }
    if(!hasManifest) {
        if(!scheme.space[0]) {
            wcscpy_s(scheme.space, L"space.wav");
        }
        if(!scheme.enter[0]) {
            wcscpy_s(scheme.enter, L"enter.wav");
        }
        if(!scheme.backspace[0]) {
            wcscpy_s(scheme.backspace, L"backspace.wav");
        }
        if(!scheme.bell[0]) {
            wcscpy_s(scheme.bell, L"bell.wav");
        }
    }
}
static void loadSoundScheme(LPCWSTR themeDir) {
    loadSoundSchemeEx(themeDir, gScheme, gSchemeDir);
}
static LPCWSTR soundPickLetterFrom(const SoundScheme &scheme) {
    if(scheme.letterCount <= 0) {
        return NULL;
    }
    return scheme.letters[soundRand() % (unsigned)scheme.letterCount];
}
static LPCWSTR soundPickLetter() {
    return soundPickLetterFrom(gScheme);
}
static void playSoundThemeFile(LPCWSTR themeDir, LPCWSTR fileName) {
    const WCHAR* root = soundRootDir();
    if(!root || !themeDir || !themeDir[0] || !fileName || !fileName[0]) {
        return;
    }
    WCHAR path[MAX_PATH];
    swprintf_s(path, MAX_PATH, L"%s\\%s\\%s", root, themeDir, fileName);
    PlaySoundW(path, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}
// Plays the matching sound for a key. `special` is true for non-character
// keys (Tab, Home, arrows...), which use bell.wav when the scheme defines it.
void playKeySound(UINT vk, BOOL special) {
    if(!soundEnabled || soundMuted) {
        return;
    }
    loadSoundScheme(soundThemeName);
    LPCWSTR file = NULL;
    if(vk == 0x08) {
        file = gScheme.backspace[0] ? gScheme.backspace : soundPickLetter();
    } else if(vk == 0x0D) {
        file = gScheme.enter[0] ? gScheme.enter : soundPickLetter();
    } else if(vk == 0x20) {
        file = gScheme.space[0] ? gScheme.space : soundPickLetter();
    } else if(special) {
        file = gScheme.bell[0] ? gScheme.bell : soundPickLetter();
    } else {
        file = soundPickLetter();
    }
    playSoundThemeFile(soundThemeName, file);
}
// Used by the "preview" button in the dialog; ignores the enable flag so the
// user can audition a pack before turning sounds on. The global mute still
// silences it, so the tray mute switch really means silence.
void previewSoundTheme(LPCWSTR themeDir) {
    if(soundMuted) {
        return;
    }
    loadSoundScheme(themeDir);
    playSoundThemeFile(themeDir, soundPickLetter());
}
// Mouse clicks use a separate theme/cache so the keyboard and mouse can use
// different packs without reloading the scheme on every event.
void playMouseSound() {
    if(!mouseSoundEnabled || soundMuted) {
        return;
    }
    LPCWSTR theme = mouseSoundThemeName[0] ? mouseSoundThemeName : soundThemeName;
    loadSoundSchemeEx(theme, gMouseScheme, gMouseSchemeDir);
    LPCWSTR file = gMouseScheme.bell[0] ? gMouseScheme.bell : soundPickLetterFrom(gMouseScheme);
    playSoundThemeFile(theme, file);
}
void previewMouseSoundTheme(LPCWSTR themeDir) {
    if(soundMuted) {
        return;
    }
    loadSoundSchemeEx(themeDir, gMouseScheme, gMouseSchemeDir);
    playSoundThemeFile(themeDir, soundPickLetterFrom(gMouseScheme));
}
static void refreshSoundThemeComboFor(HWND hwndDlg, int comboId, LPCWSTR selected) {
    HWND hSound = GetDlgItem(hwndDlg, comboId);
    if(!hSound) {
        return;
    }
    ComboBox_ResetContent(hSound);
    for(int i = 0; i < soundThemeListCount; i++) {
        ComboBox_InsertString(hSound, i, soundDisplayName(soundThemeList[i]));
    }
    int sel = soundThemeIndex(selected);
    if(sel < 0 && soundThemeListCount > 0) {
        sel = 0;
    }
    if(sel >= 0) {
        ComboBox_SetCurSel(hSound, sel);
    }
}
static void refreshSoundThemeCombo(HWND hwndDlg) {
    scanSoundThemes();
    refreshSoundThemeComboFor(hwndDlg, IDC_SOUNDTHEME, soundThemeName);
    refreshSoundThemeComboFor(hwndDlg, IDC_MOUSESOUNDTHEME, mouseSoundThemeName);
}
// The settings dialog keeps its own copy of the two keycap switches so that
// flipping styles back and forth does not lose the user's choice and a
// cancelled dialog leaves the live settings untouched.
static BOOL dlgKeyCap3D = TRUE;
static BOOL dlgKeyCapUseLabelFont = FALSE;

// Keep the keycap switches in step with the selected style:
//   text (0)      : 3D off and disabled, "follow font" forced on and disabled
//   presets 1..7  : both switches editable
//   presets 8..12 : dedicated 3D caps, so 3D is forced on and disabled
static void syncKeyCap3DControl(HWND hwndDlg) {
    int style = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_KEYICONSTYLE));
    HWND h3D = GetDlgItem(hwndDlg, IDC_KEYCAP3D);
    HWND hFont = GetDlgItem(hwndDlg, IDC_KEYCAPFONT);

    if(style >= 8) {
        CheckDlgButton(hwndDlg, IDC_KEYCAP3D, BST_CHECKED);
        EnableWindow(h3D, FALSE);
    } else if(style >= 1) {
        CheckDlgButton(hwndDlg, IDC_KEYCAP3D, dlgKeyCap3D ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(h3D, TRUE);
    } else {
        CheckDlgButton(hwndDlg, IDC_KEYCAP3D, BST_UNCHECKED);
        EnableWindow(h3D, FALSE);
    }

    if(style == 0) {
        CheckDlgButton(hwndDlg, IDC_KEYCAPFONT, BST_CHECKED);
        EnableWindow(hFont, FALSE);
    } else {
        CheckDlgButton(hwndDlg, IDC_KEYCAPFONT, dlgKeyCapUseLabelFont ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(hFont, TRUE);
    }
}

#define IDI_TRAY       100
#define IDI_TRAY_NUM   102
#define IDI_TRAY_CAPS  103
#define WM_TRAYMSG     101
#define MENU_CONFIG    32
#define MENU_EXIT      33
#define MENU_RESTORE   34
#define MENU_TRAY_NUM  35
#define MENU_TRAY_CAPS 36
#define MENU_OSK       37
#define MENU_SOUNDMUTE 38
#define MENU_AUTOSTART 39
#define MENU_STATS     40
#define MENU_SHOWKEYS  41
#define MENU_ABOUT     42
// Timer callbacks run on a timer-queue thread, so they only post these
// messages; all painting/state work then happens on the UI thread.
#define WM_APP_TICKER_TICK  (WM_APP + 1)
#define WM_APP_PREVIEW_TICK (WM_APP + 2)
#define WM_APP_SHOW_SETTINGS (WM_APP + 3)
#define WM_APP_LANG_RESTART  (WM_APP + 4)

// --- tray lock indicators ------------------------------------------------
// Optional extra notification icons that mirror the NumLock / CapsLock LED
// state. They are drawn at the current small-icon size so they stay crisp on
// high-DPI displays.
static NOTIFYICONDATA nid; // main app icon
static UINT gTaskbarCreatedMsg = 0; // broadcast by Explorer after a restart
static HMENU hPopMenu = NULL;
static NOTIFYICONDATA nidNum, nidCaps;
static BOOL trayNumAdded = FALSE, trayCapsAdded = FALSE;
static BOOL lastNumLock = FALSE, lastCapsLock = FALSE;
static HICON hNumOn = NULL, hNumOff = NULL, hCapsOn = NULL, hCapsOff = NULL;
static int trayIconPixels = 0;

static HICON createTrayLockIcon(BOOL caps, BOOL on) {
    int size = GetSystemMetrics(SM_CXSMICON);
    if(size < 16) {
        size = 16;
    }
    if(size > 48) {
        size = 48;
    }
    Bitmap bmp(size, size, PixelFormat32bppARGB);
    {
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.Clear(Color(0, 0, 0, 0));

        REAL s = (REAL)size;
        REAL inset = s * 0.06f;
        RectF body(inset, inset, s - 2*inset, s - 2*inset);
        REAL radius = s * 0.18f;
        REAL d = radius * 2;
        GraphicsPath path;
        path.AddArc(body.X, body.Y, d, d, 180, 90);
        path.AddArc(body.X + body.Width - d, body.Y, d, d, 270, 90);
        path.AddArc(body.X + body.Width - d, body.Y + body.Height - d, d, d, 0, 90);
        path.AddArc(body.X, body.Y + body.Height - d, d, d, 90, 90);
        path.CloseFigure();

        Color bg = on ? Color(255, 34, 139, 74) : Color(255, 70, 74, 82);
        Color fg = on ? Color(255, 255, 255, 255) : Color(255, 170, 175, 185);
        Color edge = on ? Color(255, 96, 205, 128) : Color(255, 112, 117, 126);
        SolidBrush bgBrush(bg);
        g.FillPath(&bgBrush, &path);
        Pen edgePen(edge, 1.0f);
        g.DrawPath(&edgePen, &path);

        SolidBrush fgBrush(fg);
        if(caps) {
            Font font(L"Segoe UI", s * 0.68f, FontStyleBold, UnitPixel);
            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentCenter);
            fmt.SetLineAlignment(StringAlignmentCenter);
            g.DrawString(on ? L"A" : L"a", 1, &font,
                    RectF(0, -s * 0.04f, s, s), &fmt, &fgBrush);
        } else {
            REAL step = s * 0.205f;
            REAL dot = s * 0.062f;
            REAL cx = s / 2;
            REAL cy = s / 2;
            for(int row = 0; row < 3; row++) {
                for(int col = 0; col < 3; col++) {
                    REAL x = cx + (col - 1) * step - dot;
                    REAL y = cy + (row - 1) * step - dot;
                    g.FillEllipse(&fgBrush, x, y, 2 * dot, 2 * dot);
                }
            }
        }
    }

    // Copy the GDI+ bitmap into a top-down 32bpp DIB section so the per-pixel
    // alpha survives (Bitmap::GetHBITMAP would composite it away).
    BITMAPV5HEADER bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void *bits = NULL;
    HDC screen = GetDC(NULL);
    HBITMAP color = CreateDIBSection(screen, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, screen);
    if(!color || !bits) {
        return NULL;
    }
    BitmapData data;
    Rect lockRect(0, 0, size, size);
    if(bmp.LockBits(&lockRect, ImageLockModeRead, PixelFormat32bppARGB, &data) == Ok) {
        for(int y = 0; y < size; y++) {
            memcpy((BYTE *)bits + y*size*4,
                    (BYTE *)data.Scan0 + y*data.Stride, (size_t)size*4);
        }
        bmp.UnlockBits(&data);
    }

    BYTE maskBits[((48 + 15) / 16) * 2 * 48];
    ZeroMemory(maskBits, sizeof(maskBits));
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits);
    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = mask;
    ii.hbmColor = color;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

static void ensureTrayLockIcons() {
    int size = GetSystemMetrics(SM_CXSMICON);
    if(size < 16) {
        size = 16;
    }
    if(size > 48) {
        size = 48;
    }
    if(trayIconPixels == size && hNumOn && hNumOff && hCapsOn && hCapsOff) {
        return;
    }
    if(hNumOn) { DestroyIcon(hNumOn); hNumOn = NULL; }
    if(hNumOff) { DestroyIcon(hNumOff); hNumOff = NULL; }
    if(hCapsOn) { DestroyIcon(hCapsOn); hCapsOn = NULL; }
    if(hCapsOff) { DestroyIcon(hCapsOff); hCapsOff = NULL; }
    hNumOn = createTrayLockIcon(FALSE, TRUE);
    hNumOff = createTrayLockIcon(FALSE, FALSE);
    hCapsOn = createTrayLockIcon(TRUE, TRUE);
    hCapsOff = createTrayLockIcon(TRUE, FALSE);
    trayIconPixels = size;
}

static void syncTrayMenuChecks() {
    if(!hPopMenu) {
        return;
    }
    CheckMenuItem(hPopMenu, MENU_TRAY_NUM,
            MF_BYCOMMAND | (trayNumLockIcon ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hPopMenu, MENU_TRAY_CAPS,
            MF_BYCOMMAND | (trayCapsLockIcon ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hPopMenu, MENU_SOUNDMUTE,
            MF_BYCOMMAND | (soundMuted ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hPopMenu, MENU_AUTOSTART,
            MF_BYCOMMAND | (autoStartEnabled ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hPopMenu, MENU_SHOWKEYS,
            MF_BYCOMMAND | (displayEnabled ? MF_CHECKED : MF_UNCHECKED));
}

#define KEYCASTOW_RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"

static BOOL queryAutoStart() {
    HKEY key;
    if(RegOpenKeyExW(HKEY_CURRENT_USER, KEYCASTOW_RUN_KEY, 0, KEY_QUERY_VALUE, &key)
            != ERROR_SUCCESS) {
        return FALSE;
    }
    WCHAR buf[MAX_PATH + 4];
    DWORD cb = sizeof(buf);
    DWORD type = 0;
    BOOL enabled = (RegQueryValueExW(key, L"TypeLens", NULL, &type,
            (LPBYTE)buf, &cb) == ERROR_SUCCESS && type == REG_SZ && cb > sizeof(WCHAR));
    RegCloseKey(key);
    return enabled;
}

static BOOL setAutoStart(BOOL enable) {
    HKEY key;
    if(RegCreateKeyExW(HKEY_CURRENT_USER, KEYCASTOW_RUN_KEY, 0, NULL, 0,
            KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) {
        return FALSE;
    }
    BOOL ok = FALSE;
    if(enable) {
        WCHAR exe[MAX_PATH];
        if(GetModuleFileNameW(NULL, exe, MAX_PATH) > 0) {
            WCHAR cmd[MAX_PATH + 4];
            swprintf_s(cmd, MAX_PATH + 4, L"\"%s\"", exe);
            ok = (RegSetValueExW(key, L"TypeLens", 0, REG_SZ,
                    (const BYTE *)cmd,
                    (DWORD)((wcslen(cmd) + 1) * sizeof(WCHAR))) == ERROR_SUCCESS);
        }
    } else {
        LSTATUS st = RegDeleteValueW(key, L"TypeLens");
        ok = (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    if(ok) {
        autoStartEnabled = enable ? TRUE : FALSE;
    }
    return ok;
}

static void updateTrayLockIcons(BOOL force) {
    static BOOL locksInitialized = FALSE;
    if(!locksInitialized) {
        capsLockOn = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
        numLockOn = (GetKeyState(VK_NUMLOCK) & 0x0001) != 0;
        locksInitialized = TRUE;
    }
    BOOL num = numLockOn;
    BOOL caps = capsLockOn;

    if(trayNumLockIcon || trayCapsLockIcon) {
        ensureTrayLockIcons();
    }

    if(trayNumLockIcon) {
        if(!trayNumAdded || force || num != lastNumLock) {
            ZeroMemory(&nidNum, sizeof(nidNum));
            nidNum.cbSize = sizeof(nidNum);
            nidNum.hWnd = hMainWnd;
            nidNum.uID = IDI_TRAY_NUM;
            nidNum.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
            nidNum.uCallbackMessage = WM_TRAYMSG;
            nidNum.hIcon = num ? hNumOn : hNumOff;
            if(!nidNum.hIcon) {
                nidNum.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ICON1));
            }
            wcscpy_s(nidNum.szTip, _countof(nidNum.szTip),
                    num ? T(L"小键盘灯：开") : T(L"小键盘灯：关"));
            BOOL ok = Shell_NotifyIcon(trayNumAdded ? NIM_MODIFY : NIM_ADD, &nidNum);
            trayNumAdded = ok ? TRUE : FALSE;
        }
    } else if(trayNumAdded) {
        Shell_NotifyIcon(NIM_DELETE, &nidNum);
        trayNumAdded = FALSE;
    }

    if(trayCapsLockIcon) {
        if(!trayCapsAdded || force || caps != lastCapsLock) {
            ZeroMemory(&nidCaps, sizeof(nidCaps));
            nidCaps.cbSize = sizeof(nidCaps);
            nidCaps.hWnd = hMainWnd;
            nidCaps.uID = IDI_TRAY_CAPS;
            nidCaps.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
            nidCaps.uCallbackMessage = WM_TRAYMSG;
            nidCaps.hIcon = caps ? hCapsOn : hCapsOff;
            if(!nidCaps.hIcon) {
                nidCaps.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ICON1));
            }
            wcscpy_s(nidCaps.szTip, _countof(nidCaps.szTip),
                    caps ? T(L"大写锁定：开") : T(L"大写锁定：关"));
            BOOL ok = Shell_NotifyIcon(trayCapsAdded ? NIM_MODIFY : NIM_ADD, &nidCaps);
            trayCapsAdded = ok ? TRUE : FALSE;
        }
    } else if(trayCapsAdded) {
        Shell_NotifyIcon(NIM_DELETE, &nidCaps);
        trayCapsAdded = FALSE;
    }

    lastNumLock = num;
    lastCapsLock = caps;
    syncTrayMenuChecks();
}

// Re-creates the notification icons after Explorer restarts. The shell
// broadcasts "TaskbarCreated" to every top-level window when the taskbar is
// rebuilt; without re-adding, the icons stay gone.
static void restoreTrayIcons() {
    if(nid.hWnd) {
        Shell_NotifyIcon(NIM_ADD, &nid);
    }
    // Force the lock indicators to be added again rather than modified.
    trayNumAdded = FALSE;
    trayCapsAdded = FALSE;
    updateTrayLockIcons(TRUE);
}

static void removeTrayLockIcons() {
    if(trayNumAdded) {
        Shell_NotifyIcon(NIM_DELETE, &nidNum);
        trayNumAdded = FALSE;
    }
    if(trayCapsAdded) {
        Shell_NotifyIcon(NIM_DELETE, &nidCaps);
        trayCapsAdded = FALSE;
    }
    if(hNumOn) { DestroyIcon(hNumOn); hNumOn = NULL; }
    if(hNumOff) { DestroyIcon(hNumOff); hNumOff = NULL; }
    if(hCapsOn) { DestroyIcon(hCapsOn); hCapsOn = NULL; }
    if(hCapsOff) { DestroyIcon(hCapsOff); hCapsOff = NULL; }
    trayIconPixels = 0;
}

// Launches the classic Windows On-Screen Keyboard. A 32-bit process must use
// Sysnative on 64-bit Windows; otherwise WOW64 redirects System32 to SysWOW64,
// where osk.exe does not exist.
static void openOnScreenKeyboard() {
    WCHAR winDir[MAX_PATH];
    if(!GetWindowsDirectoryW(winDir, MAX_PATH)) {
        return;
    }
    BOOL wow64 = FALSE;
    IsWow64Process(GetCurrentProcess(), &wow64);
    WCHAR path[MAX_PATH];
    swprintf_s(path, MAX_PATH,
            wow64 ? L"%s\\Sysnative\\osk.exe" : L"%s\\System32\\osk.exe", winDir);
    if(GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        swprintf_s(path, MAX_PATH, L"%s\\System32\\osk.exe", winDir);
    }
    if(GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        ShellExecuteW(NULL, L"open", L"osk.exe", NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL);
}

void showText(LPCWSTR text, int behavior);

#ifdef _DEBUG
WCHAR capFile[MAX_PATH];
FILE *capStream = NULL;
WCHAR recordFN[MAX_PATH];
int replayStatus = 0;
#define MENU_REPLAY    35
struct Displayed {
    DWORD tm;
    int behavior;
    size_t len;
    Displayed(DWORD t, int b, size_t l) {
        tm = t;
        behavior = b;
        len = l;
    }
};
DWORD WINAPI replay(LPVOID ptr)
{
    replayStatus = 1;
    FILE *stream;
    WCHAR tmp[256];
    errno_t err = _wfopen_s(&stream, (LPCWSTR)ptr, L"rb");
    Displayed dp(0, 0, 0);
    fread(&dp, sizeof(Displayed), 1, stream);
    fread(tmp, sizeof(WCHAR), dp.len, stream);
    showText(tmp, dp.behavior);
    DWORD lastTm = dp.tm;
    while(replayStatus == 1 && fread(&dp, sizeof(Displayed), 1, stream) == 1) {
        Sleep(dp.tm - lastTm);
        lastTm = dp.tm;
        fread(tmp, sizeof(WCHAR), dp.len, stream);
        tmp[dp.len] = '\0';
        showText(tmp, dp.behavior);
    }
    fclose(stream);
    replayStatus = 0;
    return 0;
}
#include <sstream>
WCHAR logFile[MAX_PATH];
FILE *logStream;
void log(const std::stringstream & line) {
    fprintf(logStream,"%s",line.str().c_str());
}
#endif
void stamp(HWND hwnd, LPCWSTR text) {
    if(!text || text[0] == L'\0') {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    RECT rt;
    GetWindowRect(hwnd,&rt);
    HDC hdc = GetDC(hwnd);
    HDC memDC = ::CreateCompatibleDC(hdc);
    HBITMAP memBitmap = ::CreateCompatibleBitmap(hdc, desktopRect.right - desktopRect.left, desktopRect.bottom - desktopRect.top);
    ::SelectObject(memDC,memBitmap);
    Graphics g(memDC);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.Clear(clearColor);

    RectF rc((REAL)labelSettings.borderSize, (REAL)labelSettings.borderSize, 0.0, 0.0);
    SizeF stringSize, layoutSize((REAL)desktopRect.right - desktopRect.left-2*labelSettings.borderSize, (REAL)desktopRect.bottom - desktopRect.top-2*labelSettings.borderSize);
    StringFormat format;
    format.SetAlignment(StringAlignmentCenter);
    g.MeasureString(text, wcslen(text), fontPlus, layoutSize, &format, &stringSize);
    rc.Width = stringSize.Width;
    rc.Height = stringSize.Height;
    SIZE wndSize = {2*labelSettings.borderSize+(LONG)rc.Width, 2*labelSettings.borderSize+(LONG)rc.Height};
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, wndSize.cx, wndSize.cy, SWP_NOMOVE|SWP_NOACTIVATE);

    SolidBrush bgBrush(Color::Color(0xaf007cfe));
    g.FillRectangle(&bgBrush, rc);
    SolidBrush textBrushPlus(Color(0xaf303030));
    g.DrawString(text, wcslen(text), fontPlus, rc, &format, &textBrushPlus);
    SolidBrush brushPlus(Color::Color(0xaffefefe));
    rc.X += 2;
    rc.Y += 2;
    g.DrawString(text, wcslen(text), fontPlus, rc, &format, &brushPlus);

    POINT ptSrc = {0, 0};
    POINT ptDst = {rt.left, rt.top};
    BLENDFUNCTION blendFunction;
    blendFunction.AlphaFormat = AC_SRC_ALPHA;
    blendFunction.BlendFlags = 0;
    blendFunction.BlendOp = AC_SRC_OVER;
    blendFunction.SourceConstantAlpha = 255;
    ::UpdateLayeredWindow(hwnd,hdc,&ptDst,&wndSize,memDC,&ptSrc,0,&blendFunction,2);
    ::DeleteDC(memDC);
    ::DeleteObject(memBitmap);
    ReleaseDC(hwnd, hdc);
}
void updateLayeredWindow(HWND hwnd) {
    POINT ptSrc = {0, 0};
    BLENDFUNCTION blendFunction;
    blendFunction.AlphaFormat = AC_SRC_ALPHA;
    blendFunction.BlendFlags = 0;
    blendFunction.BlendOp = AC_SRC_OVER;
    blendFunction.SourceConstantAlpha = 255;
    HDC hdcBuf = gCanvas->GetHDC();
    HDC hdc = GetDC(hwnd);
    ::UpdateLayeredWindow(hwnd,hdc,&canvasOrigin,&canvasSize,hdcBuf,&ptSrc,0,&blendFunction,2);
    ReleaseDC(hwnd, hdc);
    gCanvas->ReleaseHDC(hdcBuf);
}
static void tickerBandRect(RectF &band) {
    int pct = tickerWidthPercent;
    if(pct < 5) {
        pct = 5;
    }
    if(pct > 100) {
        pct = 100;
    }
    REAL avail = (REAL)(canvasSize.cx - 2*TICKER_MARGIN);
    REAL w = avail * pct / 100.0f;
    if(tickerDirection == 0) {
        band.X = (REAL)(canvasSize.cx - TICKER_MARGIN) - w;
    } else {
        band.X = (REAL)TICKER_MARGIN;
    }
    band.Width = w;
    if(tickerLabelHeight > 0) {
        // Reserve enough room above/below the band for the shadow and glow so
        // they are not clipped, and so the layered window stays small.
        REAL padUp = (REAL)TICKER_TOP_MARGIN;
        REAL padDown = (REAL)TICKER_BOTTOM_MARGIN;
        REAL glowPad = (REAL)labelSettings.borderSize + 8;
        if(padUp < glowPad) {
            padUp = glowPad;
        }
        if(padDown < glowPad) {
            padDown = glowPad;
        }
        band.Y = (tickerVertical == 1) ? padUp
                : (REAL)canvasSize.cy - tickerLabelHeight - padDown;
        band.Height = tickerLabelHeight;
    } else {
        band.Y = (tickerVertical == 1) ? 0.0f : (REAL)(canvasSize.cy - 1);
        band.Height = 1;
    }
}
// The main layered window only needs to cover the ticker band. Keeping it at
// desktop height made every 40 ms frame clear and upload a full-screen ARGB
// surface, which is what made the 3D styles feel sluggish on large monitors.
static void sizeTickerCanvas() {
    if(!tickerMode) {
        return;
    }
    REAL padUp = (REAL)TICKER_TOP_MARGIN;
    REAL padDown = (REAL)TICKER_BOTTOM_MARGIN;
    REAL glowPad = (REAL)labelSettings.borderSize + 8;
    if(padUp < glowPad) {
        padUp = glowPad;
    }
    if(padDown < glowPad) {
        padDown = glowPad;
    }
    canvasSize.cx = desktopRect.right - desktopRect.left;
    canvasSize.cy = (LONG)(tickerLabelHeight + padUp + padDown);
    canvasOrigin.x = desktopRect.left;
    canvasOrigin.y = (tickerVertical == 1)
            ? desktopRect.top
            : desktopRect.bottom - canvasSize.cy;
}
// Cached text measurement: the same chunk is measured twice per frame (once
// for layout, once for centering the legend), and remains unchanged while it
// is merely being held on screen.
static void measureChunk(KeyLabel &kl, DWORD len, const Font* font, REAL &w, REAL &h) {
    if(kl.measuredLen != len || kl.measuredFont != font) {
        if(len > 0) {
            RectF box;
            gCanvas->MeasureString(kl.text, (INT)len, font, PointF(0, 0), &box);
            kl.measuredWidth = box.Width;
            kl.measuredHeight = box.Height;
        } else {
            kl.measuredWidth = 0;
            kl.measuredHeight = 0;
        }
        kl.measuredLen = len;
        kl.measuredFont = font;
    }
    w = kl.measuredWidth;
    h = kl.measuredHeight;
}
// Highest opacity ratio among the visible chunks; used to skip frames when
// nothing fades or reveals.
static REAL tickerOpacity() {
    REAL r = 0;
    for(DWORD i = 0; i < labelCount; i++) {
        REAL ri = 1.0f*keyLabels[i].time/labelSettings.fadeDuration;
        if(ri > 1.0f) {
            ri = 1.0f;
        }
        if(ri > r) {
            r = ri;
        }
    }
    return r;
}
static void tickerPruneDead() {
    DWORD n = 0;
    for(DWORD i = 0; i < labelCount; i++) {
        if(keyLabels[i].time > 0 && keyLabels[i].length > 0) {
            if(n != i) {
                keyLabels[n].text = keyLabels[i].text;
                keyLabels[n].length = keyLabels[i].length;
                keyLabels[n].reveal = keyLabels[i].reveal;
                keyLabels[n].time = keyLabels[i].time;
                keyLabels[n].fade = keyLabels[i].fade;
                keyLabels[n].rect = keyLabels[i].rect;
                keyLabels[n].measuredLen = keyLabels[i].measuredLen;
                keyLabels[n].measuredFont = keyLabels[i].measuredFont;
                keyLabels[n].measuredWidth = keyLabels[i].measuredWidth;
                keyLabels[n].measuredHeight = keyLabels[i].measuredHeight;
            }
            n++;
        }
    }
    labelCount = n;
    if(labelCount == 0) {
        tickerAlloc = textBuffer;
    }
}
void eraseLabel(int i) {
    if(tickerMode) {
        // Clear only the ticker canvas (band + shadow/glow padding) instead of
        // the whole desktop-sized bitmap. SourceCopy is required: a normal
        // transparent fill would leave the previous frame untouched. Graphics
        // ::Clear can ignore the clip region, so the rectangle is filled
        // explicitly instead.
        CompositingMode oldMode = gCanvas->GetCompositingMode();
        gCanvas->SetCompositingMode(CompositingModeSourceCopy);
        SolidBrush clearBrush(clearColor);
        gCanvas->FillRectangle(&clearBrush, 0.0f, 0.0f,
                (REAL)canvasSize.cx, (REAL)canvasSize.cy);
        gCanvas->SetCompositingMode(oldMode);
        return;
    }
    RectF &rt = keyLabels[i].rect;
    RectF rc(rt.X-labelSettings.borderSize, rt.Y-labelSettings.borderSize, rt.Width+2*labelSettings.borderSize+1, rt.Height+2*labelSettings.borderSize+1);
    gCanvas->SetClip(rc);
    gCanvas->Clear(clearColor);
    gCanvas->ResetClip();
}
void drawLabelFrame(Graphics* g, const Pen* pen, const Brush* brush, RectF &rc, REAL cornerSize) {
    if(cornerSize > 0) {
        GraphicsPath path;
        REAL dx = rc.Width - cornerSize, dy = rc.Height - cornerSize;
        path.AddArc(rc.X, rc.Y, cornerSize, cornerSize, 170, 90);
        path.AddArc(rc.X + dx, rc.Y, cornerSize, cornerSize, 270, 90);
        path.AddArc(rc.X + dx, rc.Y + dy, cornerSize, cornerSize, 0, 90);
        path.AddArc(rc.X, rc.Y + dy, cornerSize, cornerSize, 90, 90);
        path.CloseFigure();

        g->DrawPath(pen, &path);
        g->FillPath(brush, &path);
    } else {
        g->DrawRectangle(pen, rc.X, rc.Y, rc.Width, rc.Height);
        g->FillRectangle(brush, rc.X, rc.Y, rc.Width, rc.Height);
    }
}
#define BR(alpha, bgr) (alpha<<24|bgr>>16|(bgr&0x0000ff00)|(bgr&0x000000ff)<<16)
static BOOL tickerNeedsIconFont(LPCWSTR text, DWORD len) {
    for(DWORD i = 0; i < len; i++) {
        WCHAR c = text[i];
        if(c == 0x00B7 || c == 0x00D7) { // space / clear glyphs
            return TRUE;
        }
        if((c >= 0x2190 && c <= 0x21FF) ||
           (c >= 0x2200 && c <= 0x22FF) ||
           (c >= 0x2300 && c <= 0x24FF) ||
           (c >= 0x25A0 && c <= 0x27BF) ||
           (c >= 0x2900 && c <= 0x297F) ||
           (c >= 0x2B00 && c <= 0x2BFF)) {
            return TRUE;
        }
    }
    return FALSE;
}
static BOOL tickerIsLegendText(LPCWSTR text) {
    static const LPCWSTR legends[] = {
        L"Backspace", L"Tab", L"Esc", L"Clear", L"Enter", L"Shift", L"Ctrl", L"Alt",
        L"Pause", L"Caps Lock", L"PgUp", L"PgDn", L"End", L"Home",
        L"PrtSc", L"Ins", L"Del", L"Win", L"Menu", L"Sleep", L"Num Lock",
        L"Scroll Lock"
    };
    for(size_t i = 0; i < sizeof(legends)/sizeof(legends[0]); i++) {
        size_t n = wcslen(legends[i]);
        LPCWSTR p = text;
        while((p = wcsstr(p, legends[i])) != NULL) {
            BOOL leftOk = (p == text) || (p[-1] == L' ') || (p[-1] == L'-') || (p[-1] == L'(');
            WCHAR next = p[n];
            BOOL rightOk = (next == L'\0') || (next == L' ') || (next == L'-') || (next == L')');
            if(leftOk && rightOk) {
                return TRUE;
            }
            p++;
        }
    }
    return FALSE;
}
static BOOL tickerIsKeycap(LPCWSTR text, DWORD len) {
    if(tickerNeedsIconFont(text, len)) {
        return TRUE;
    }
    if(tickerIsLegendText(text)) {
        return TRUE;
    }
    if(len >= 2 && len <= 3 && text[0] == L'F') {
        for(DWORD i = 1; i < len; i++) {
            if(text[i] < L'0' || text[i] > L'9') {
                return FALSE;
            }
        }
        return TRUE;
    }
    return FALSE;
}
// Returns 0 for non-mouse chunks, otherwise a mouse action code:
// low nibble = button (1 left, 2 right, 3 middle, 4 side),
// high nibble = mode (0 click, 1 down, 2 up, 3 double).
// 100 = move, 101 = wheel up, 102 = wheel down, 103 = horizontal wheel.
static int tickerMouseKind(LPCWSTR text, DWORD len) {
    if(len < 1 || len > 2) {
        return 0;
    }
    int btn = 0;
    switch(text[0]) {
        case 0x261C: btn = 1; break;
        case 0x261E: btn = 2; break;
        case 0x261D: btn = 3; break;
        case 0x25C1: btn = 4; break;
        case 0x2725: return 100;
        case 0x2912: return 101;
        case 0x2913: return 102;
        case 0x2194: return 103;
        default: return 0;
    }
    if(len == 1) {
        return btn;
    }
    if(text[1] == text[0]) {
        return btn | (3 << 4);
    }
    if(text[1] == 0x2193) {
        return btn | (1 << 4);
    }
    if(text[1] == 0x2191) {
        return btn | (2 << 4);
    }
    return 0;
}
// Like tickerMouseKind, but also recognizes a mouse glyph at the end of a
// combined label such as "Ctrl - ☜↓". `prefixLen` receives the number of
// characters before the glyph (0 for a plain mouse label).
static int tickerMouseKindEx(LPCWSTR text, DWORD len, DWORD &prefixLen) {
    for(DWORD p = 0; p < len; p++) {
        int kind = tickerMouseKind(text + p, len - p);
        if(kind) {
            while(p > 0 && (text[p-1] == L' ' || text[p-1] == L'\t')) {
                p--;
            }
            prefixLen = p;
            return kind;
        }
    }
    prefixLen = 0;
    return 0;
}
static void drawMouseGlyph(Graphics* g, const RectF& cap, int kind, REAL r, const Color& fg) {
    int btn = kind & 0x0F;
    int mode = (kind >> 4) & 0x0F;
    BOOL special = (kind >= 100);
    if(special) {
        btn = 0;
        mode = 0;
    }

    REAL cx = cap.X + cap.Width/2;
    REAL cy = cap.Y + cap.Height/2;
    REAL bodyH = cap.Height * 0.68f;
    REAL bodyW = bodyH * 0.62f;
    RectF body(cx - bodyW/2, cy - bodyH/2 + 1, bodyW, bodyH);

    GraphicsPath bodyPath;
    bodyPath.AddArc(body.X, body.Y, bodyW, bodyW, 180, 180);
    bodyPath.AddArc(body.X, body.Y + bodyH - bodyW, bodyW, bodyW, 0, 180);
    bodyPath.CloseFigure();

    REAL topH = bodyH * 0.42f;
    int accentAlpha = (mode == 2) ? (int)(r*140) : (int)(r*255);
    Color leftColor((BYTE)accentAlpha, 34, 211, 238);
    Color rightColor((BYTE)accentAlpha, 251, 146, 60);
    Color midColor((BYTE)accentAlpha, 74, 222, 128);
    Color sideColor((BYTE)accentAlpha, 192, 132, 252);
    SolidBrush leftBrush(leftColor), rightBrush(rightColor), midBrush(midColor), sideBrush(sideColor);

    g->SetClip(&bodyPath);
    if(!special) {
        if(btn == 1) {
            g->FillRectangle(&leftBrush, body.X, body.Y, bodyW/2, topH);
        } else if(btn == 2) {
            g->FillRectangle(&rightBrush, cx, body.Y, bodyW/2, topH);
        } else if(btn == 3) {
            g->FillRectangle(&midBrush, cx - bodyW*0.13f, body.Y, bodyW*0.26f, topH);
        } else if(btn == 4) {
            g->FillRectangle(&sideBrush, body.X, body.Y + topH*0.35f, bodyW*0.22f, bodyH*0.38f);
        }
    }
    g->ResetClip();

    RectF wheel(cx - bodyW*0.11f, body.Y + bodyH*0.07f, bodyW*0.22f, bodyH*0.22f);
    if((!special && btn == 3) || kind == 101 || kind == 102 || kind == 103) {
        g->FillEllipse(&midBrush, wheel);
    }

    Pen fgPen(fg, 1.6f);
    g->DrawPath(&fgPen, &bodyPath);
    g->DrawLine(&fgPen, cx, body.Y + 1, cx, body.Y + topH);
    g->DrawEllipse(&fgPen, wheel);

    if(special) {
        if(kind == 100) {
            Pen motion(fg, 1.4f);
            g->DrawLine(&motion, body.X - 5, cy - 4, body.X - 1, cy - 4);
            g->DrawLine(&motion, body.X - 7, cy + 2, body.X - 2, cy + 2);
        } else {
            SolidBrush arrowBrush(fg);
            REAL ay = body.Y - 2;
            if(kind == 101) {
                GraphicsPath tri;
                tri.AddLine(PointF(cx - 3.5f, ay), PointF(cx + 3.5f, ay));
                tri.AddLine(PointF(cx + 3.5f, ay), PointF(cx, ay - 5.0f));
                tri.CloseFigure();
                g->FillPath(&arrowBrush, &tri);
            } else if(kind == 102) {
                GraphicsPath tri;
                tri.AddLine(PointF(cx - 3.5f, ay - 5.0f), PointF(cx + 3.5f, ay - 5.0f));
                tri.AddLine(PointF(cx + 3.5f, ay - 5.0f), PointF(cx, ay));
                tri.CloseFigure();
                g->FillPath(&arrowBrush, &tri);
            } else if(kind == 103) {
                GraphicsPath triL, triR;
                triL.AddLine(PointF(cx - 2.0f, ay - 4.5f), PointF(cx - 2.0f, ay - 0.5f));
                triL.AddLine(PointF(cx - 2.0f, ay - 0.5f), PointF(cx - 7.0f, ay - 2.5f));
                triL.CloseFigure();
                triR.AddLine(PointF(cx + 2.0f, ay - 4.5f), PointF(cx + 2.0f, ay - 0.5f));
                triR.AddLine(PointF(cx + 2.0f, ay - 0.5f), PointF(cx + 7.0f, ay - 2.5f));
                triR.CloseFigure();
                g->FillPath(&arrowBrush, &triL);
                g->FillPath(&arrowBrush, &triR);
            }
            g->DrawEllipse(&fgPen, wheel);
        }
    }

    if(mode == 3) {
        SolidBrush dotBrush(fg);
        g->FillEllipse(&dotBrush, cx - 4, body.Y + bodyH - 7, 3.0f, 3.0f);
        g->FillEllipse(&dotBrush, cx + 1, body.Y + bodyH - 7, 3.0f, 3.0f);
    }
}
static REAL tickerChunkWidth(LPCWSTR text, DWORD len, REAL textWidth) {
    REAL w = textWidth + 2*labelSettings.borderSize;
    if(keyIconStyle) {
        // Keep horizontal breathing room between the legend and the cap edges.
        // This is per side, so the total added width is twice this value.
        REAL capPad = tickerLabelHeight * 0.4f;
        if(capPad < 8.0f) {
            capPad = 8.0f;
        }
        w += 2.0f * capPad;
        if(tickerMouseKind(text, len) != 0) {
            REAL minW = tickerLabelHeight * 1.25f;
            if(w < minW) {
                w = minW;
            }
        } else if(len == 1 && text[0] == 0x2423) { // wide spacebar
            REAL minW = tickerLabelHeight * 1.6f;
            if(w < minW) {
                w = minW;
            }
        }
    }
    return w;
}
static const Font* tickerFontFor(LPCWSTR text, DWORD len) {
    if(keyIconStyle) {
        if(iconFontPlus && tickerNeedsIconFont(text, len)) {
            return iconFontPlus;
        }
        if(keyCapUseLabelFont) {
            return fontPlus;
        }
        if(legendFontPlus) {
            return legendFontPlus;
        }
    }
    return fontPlus;
}
struct TickerCapStyle {
    REAL radius;
    REAL insetY;
    int borderWidth;
    BOOL shadow;
    BOOL glow;
    Color top, bottom, border, text;
    BOOL bevel;          // draw a raised top face over a darker key skirt
    Color side;          // skirt / side color
    Color highlight;     // top-edge highlight
    REAL bevelSide;      // horizontal inset of the top face
    REAL bevelTop;       // vertical inset at the top
    REAL bevelBottom;    // visible skirt height at the bottom
};
static Color capColorRef(COLORREF c, int alpha) {
    return Color((BYTE)alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}
static Color capLighten(COLORREF c, REAL f) {
    int r = GetRValue(c) + (int)((255 - GetRValue(c))*f);
    int g = GetGValue(c) + (int)((255 - GetGValue(c))*f);
    int b = GetBValue(c) + (int)((255 - GetBValue(c))*f);
    return Color(255, (BYTE)r, (BYTE)g, (BYTE)b);
}
static Color capDarkenColor(Color c, REAL f) {
    int r = (int)(c.GetR() * (1.0f - f));
    int g = (int)(c.GetG() * (1.0f - f));
    int b = (int)(c.GetB() * (1.0f - f));
    return Color(c.GetA(), (BYTE)r, (BYTE)g, (BYTE)b);
}
static Color capLightenColor(Color c, REAL f) {
    int r = c.GetR() + (int)((255 - c.GetR())*f);
    int g = c.GetG() + (int)((255 - c.GetG())*f);
    int b = c.GetB() + (int)((255 - c.GetB())*f);
    return Color(c.GetA(), (BYTE)r, (BYTE)g, (BYTE)b);
}
static TickerCapStyle getTickerCapStyle() {
    TickerCapStyle s;
    s.radius = 6;
    s.insetY = 3;
    s.borderWidth = 1;
    s.shadow = TRUE;
    s.glow = FALSE;
    s.top = Color(255, 96, 165, 250);
    s.bottom = Color(255, 37, 99, 235);
    s.border = Color(255, 30, 64, 175);
    s.text = Color(255, 255, 255, 255);
    s.bevel = FALSE;
    s.side = Color(255, 40, 44, 52);
    s.highlight = Color(255, 255, 255, 255);
    s.bevelSide = 2.0f;
    s.bevelTop = 1.0f;
    s.bevelBottom = 4.0f;
    switch(keyCapStyle) {
        case 1: // 简约
            break;
        case 2: // Cherry
            s.radius = 5;
            s.insetY = 2;
            s.borderWidth = 2;
            s.top = Color(255, 250, 250, 245);
            s.bottom = Color(255, 222, 219, 207);
            s.border = Color(255, 168, 163, 147);
            s.text = Color(255, 45, 45, 45);
            break;
        case 3: // OEM
            s.radius = 4;
            s.insetY = 2;
            s.borderWidth = 2;
            s.top = Color(255, 68, 68, 68);
            s.bottom = Color(255, 30, 30, 30);
            s.border = Color(255, 8, 8, 8);
            s.text = Color(255, 255, 255, 255);
            break;
        case 4: // SA
            s.radius = 14;
            s.insetY = 1;
            s.borderWidth = 2;
            s.top = Color(255, 148, 163, 184);
            s.bottom = Color(255, 71, 85, 105);
            s.border = Color(255, 30, 41, 59);
            s.text = Color(255, 255, 255, 255);
            break;
        case 5: // 苹果
            s.radius = 9;
            s.insetY = 3;
            s.borderWidth = 1;
            s.top = Color(255, 255, 255, 255);
            s.bottom = Color(255, 226, 229, 234);
            s.border = Color(255, 188, 193, 201);
            s.text = Color(255, 31, 41, 55);
            break;
        case 6: // 霓虹
            s.radius = 8;
            s.insetY = 2;
            s.borderWidth = 2;
            s.glow = TRUE;
            s.top = Color(255, 30, 41, 59);
            s.bottom = Color(255, 15, 23, 42);
            s.border = Color(255, 34, 211, 238);
            s.text = Color(255, 165, 243, 252);
            break;
        case 7: // 自定义
            s.radius = 8;
            s.insetY = 3;
            s.borderWidth = 1;
            s.top = capLighten(labelSettings.bgColor, 0.28f);
            s.bottom = capColorRef(labelSettings.bgColor, 255);
            s.border = capColorRef(labelSettings.borderColor, 255);
            s.text = capColorRef(labelSettings.textColor, 255);
            break;
        case 8: // 立体灰
            s.radius = 7;
            s.insetY = 2;
            s.borderWidth = 1;
            s.bevel = TRUE;
            s.side = Color(255, 64, 68, 76);
            s.top = Color(255, 238, 240, 244);
            s.bottom = Color(255, 196, 200, 208);
            s.border = Color(255, 120, 124, 132);
            s.highlight = Color(255, 255, 255, 255);
            s.text = Color(255, 35, 38, 44);
            s.bevelSide = 2.0f;
            s.bevelTop = 1.0f;
            s.bevelBottom = 4.0f;
            break;
        case 9: // 立体黑
            s.radius = 6;
            s.insetY = 2;
            s.borderWidth = 1;
            s.bevel = TRUE;
            s.side = Color(255, 16, 18, 22);
            s.top = Color(255, 74, 78, 86);
            s.bottom = Color(255, 34, 36, 42);
            s.border = Color(255, 8, 8, 10);
            s.highlight = Color(255, 150, 156, 168);
            s.text = Color(255, 240, 240, 245);
            s.bevelSide = 2.0f;
            s.bevelTop = 1.0f;
            s.bevelBottom = 4.0f;
            break;
        case 10: // 复古米白
            s.radius = 6;
            s.insetY = 2;
            s.borderWidth = 1;
            s.bevel = TRUE;
            s.side = Color(255, 118, 106, 86);
            s.top = Color(255, 247, 241, 226);
            s.bottom = Color(255, 214, 204, 182);
            s.border = Color(255, 150, 138, 116);
            s.highlight = Color(255, 255, 253, 242);
            s.text = Color(255, 70, 58, 42);
            s.bevelSide = 2.0f;
            s.bevelTop = 1.0f;
            s.bevelBottom = 4.0f;
            break;
        case 11: // 金属蓝
            s.radius = 7;
            s.insetY = 2;
            s.borderWidth = 1;
            s.bevel = TRUE;
            s.side = Color(255, 24, 48, 84);
            s.top = Color(255, 128, 186, 238);
            s.bottom = Color(255, 44, 92, 156);
            s.border = Color(255, 20, 44, 80);
            s.highlight = Color(255, 205, 232, 255);
            s.text = Color(255, 255, 255, 255);
            s.bevelSide = 2.0f;
            s.bevelTop = 1.0f;
            s.bevelBottom = 4.0f;
            break;
        case 12: // 糖果
            s.radius = 9;
            s.insetY = 2;
            s.borderWidth = 1;
            s.bevel = TRUE;
            s.side = Color(255, 176, 64, 116);
            s.top = Color(255, 255, 186, 214);
            s.bottom = Color(255, 226, 92, 150);
            s.border = Color(255, 160, 54, 104);
            s.highlight = Color(255, 255, 245, 250);
            s.text = Color(255, 255, 255, 255);
            s.bevelSide = 2.0f;
            s.bevelTop = 1.0f;
            s.bevelBottom = 5.0f;
            break;
        default:
            break;
    }
    if(keyCap3D && !s.bevel && keyCapStyle != 0) {
        s.bevel = TRUE;
        s.bevelSide = 2.0f;
        s.bevelTop = 1.0f;
        s.bevelBottom = 5.0f;
        s.side = capDarkenColor(s.bottom, 0.45f);
        s.highlight = capLightenColor(s.top, 0.7f);
    }
    if(keyCapStyle != 0 && labelSettings.borderSize > 0) {
        s.borderWidth = labelSettings.borderSize;
    }
    if(keyCapUseLabelFont) {
        s.text = capColorRef(labelSettings.textColor, 255);
    }
    return s;
}
// Height needed to contain the tallest font used by the ticker. Recomputed
// from the live font objects so the band can never be shorter than the text it
// draws (which used to produce small keycaps with overflowing legends when a
// stale height survived a settings change).
static REAL measureTickerLabelHeight() {
    RectF box, tmp;
    gCanvas->MeasureString(L"Ay", 2, fontPlus, PointF(0, 0), &box);
    if(keyIconStyle && iconFontPlus) {
        gCanvas->MeasureString(L"⌫", 1, iconFontPlus, PointF(0, 0), &tmp);
        if(tmp.Height > box.Height) {
            box.Height = tmp.Height;
        }
    }
    if(keyIconStyle && legendFontPlus) {
        gCanvas->MeasureString(L"Ctrl", 4, legendFontPlus, PointF(0, 0), &tmp);
        if(tmp.Height > box.Height) {
            box.Height = tmp.Height;
        }
    }
    return box.Height + 2*labelSettings.borderSize + 6;
}
// Draws every ticker chunk as its own label, flowing from the right edge to
// the left. Chunks are separated by `labelSpacing` pixels.
static REAL tickerMaxWidth();
static void tickerResetLine();
static void drawTicker() {
    tickerPruneDead();
    eraseLabel(0);

    RectF band;
    tickerBandRect(band);
    if(labelCount == 0) {
        return;
    }

    REAL r = tickerOpacity();

    int bgAlpha = (int)(r*labelSettings.bgOpacity);
    int textAlpha = (int)(r*labelSettings.textOpacity);
    int borderAlpha = (int)(r*labelSettings.borderOpacity);
    Pen penPlus(Color::Color(BR(borderAlpha, labelSettings.borderColor)), labelSettings.borderSize+0.0f);
    SolidBrush brushPlus(Color::Color(BR(bgAlpha, labelSettings.bgColor)));
    SolidBrush textBrushPlus(Color(BR(textAlpha, labelSettings.textColor)));

    REAL gap = (REAL)labelSpacing;
    REAL bandLeft = band.X + labelSettings.borderSize;
    REAL bandRight = band.X + band.Width - labelSettings.borderSize;
    REAL xs[MAXLABELS], ws[MAXLABELS], tws[MAXLABELS], ths[MAXLABELS];
    const Font* tfs[MAXLABELS];
    int mouseKinds[MAXLABELS];
    DWORD mousePrefixLens[MAXLABELS];
    REAL mousePrefixWs[MAXLABELS], mousePrefixHs[MAXLABELS];
    REAL totalW = 0;

    if(tickerDirection == 0) {
        // newest chunk sits at the right edge, older chunks push left
        REAL cursor = bandRight;
        for(DWORD k = labelCount; k > 0; k--) {
            DWORD i = k - 1;
            KeyLabel &kl = keyLabels[i];
            DWORD vis = (kl.reveal < kl.length) ? kl.reveal : kl.length;
            int mouseKind = 0;
            DWORD mousePrefix = 0;
            if(keyIconStyle) {
                mouseKind = tickerMouseKindEx(kl.text, kl.length, mousePrefix);
            }
            const Font* tf = tickerFontFor(kl.text, kl.length);
            REAL tw = 0, th = 0, prefixW = 0, prefixH = 0;
            if(mouseKind) {
                if(mousePrefix > 0) {
                    const Font* pf = tickerFontFor(kl.text, mousePrefix);
                    RectF pb;
                    gCanvas->MeasureString(kl.text, (INT)mousePrefix, pf, PointF(0, 0), &pb);
                    prefixW = pb.Width;
                    prefixH = pb.Height;
                    tw = prefixW + tickerLabelHeight * 0.62f;
                    th = pb.Height;
                }
            } else {
                measureChunk(kl, vis, tf, tw, th);
            }
            REAL w = tickerChunkWidth(kl.text, kl.length, tw);
            if(w < labelSettings.cornerSize + 1) {
                w = (REAL)labelSettings.cornerSize + 1;
            }
            REAL x = cursor - w;
            xs[i] = x;
            ws[i] = w;
            tws[i] = tw;
            ths[i] = th;
            tfs[i] = tf;
            mouseKinds[i] = mouseKind;
            mousePrefixLens[i] = mousePrefix;
            mousePrefixWs[i] = prefixW;
            mousePrefixHs[i] = prefixH;
            totalW += w;
            if(i + 1 < labelCount) {
                totalW += gap;
            }
            kl.rect = RectF(x, band.Y, w, band.Height);
            cursor = x - gap;
        }
    } else {
        // text starts at the left edge and grows to the right
        REAL cursor = bandLeft;
        for(DWORD i = 0; i < labelCount; i++) {
            KeyLabel &kl = keyLabels[i];
            DWORD vis = (kl.reveal < kl.length) ? kl.reveal : kl.length;
            int mouseKind = 0;
            DWORD mousePrefix = 0;
            if(keyIconStyle) {
                mouseKind = tickerMouseKindEx(kl.text, kl.length, mousePrefix);
            }
            const Font* tf = tickerFontFor(kl.text, kl.length);
            REAL tw = 0, th = 0, prefixW = 0, prefixH = 0;
            if(mouseKind) {
                if(mousePrefix > 0) {
                    const Font* pf = tickerFontFor(kl.text, mousePrefix);
                    RectF pb;
                    gCanvas->MeasureString(kl.text, (INT)mousePrefix, pf, PointF(0, 0), &pb);
                    prefixW = pb.Width;
                    prefixH = pb.Height;
                    tw = prefixW + tickerLabelHeight * 0.62f;
                    th = pb.Height;
                }
            } else {
                measureChunk(kl, vis, tf, tw, th);
            }
            REAL w = tickerChunkWidth(kl.text, kl.length, tw);
            if(w < labelSettings.cornerSize + 1) {
                w = (REAL)labelSettings.cornerSize + 1;
            }
            xs[i] = cursor;
            ws[i] = w;
            tws[i] = tw;
            ths[i] = th;
            tfs[i] = tf;
            mouseKinds[i] = mouseKind;
            mousePrefixLens[i] = mousePrefix;
            mousePrefixWs[i] = prefixW;
            mousePrefixHs[i] = prefixH;
            totalW += w;
            if(i + 1 < labelCount) {
                totalW += gap;
            }
            kl.rect = RectF(cursor, band.Y, w, band.Height);
            cursor += w + gap;
        }
    }

    // The configured width may have shrunk below the current content.
    if(totalW > tickerMaxWidth()) {
        tickerResetLine();
        return;
    }

    // one continuous bar behind all chunks so the spacing between them is
    // filled with the bar background instead of showing the desktop
    REAL barLeft, barRight;
    if(tickerDirection == 0) {
        barLeft = xs[0];
        barRight = bandRight;
    } else {
        barLeft = bandLeft;
        barRight = xs[labelCount-1] + ws[labelCount-1];
    }
    if(barLeft < band.X) {
        barLeft = band.X;
    }
    if(barRight > band.X + band.Width) {
        barRight = band.X + band.Width;
    }
    RectF barRect(barLeft, band.Y, barRight - barLeft, band.Height);
    if(barRect.Width > 0) {
        drawLabelFrame(gCanvas, &penPlus, &brushPlus, barRect, (REAL)labelSettings.cornerSize);
    }

    // In keycap mode every visible chunk gets a cap, so the 3D styles also
    // apply to normal typed text (not just special keys).
    if(keyIconStyle) {
        // The cap style and its colors are identical for every chunk in a
        // frame, so build the pens/brushes once instead of per chunk.
        TickerCapStyle cs = getTickerCapStyle();
        Color top((BYTE)(cs.top.GetA()*r), cs.top.GetR(), cs.top.GetG(), cs.top.GetB());
        Color bottom((BYTE)(cs.bottom.GetA()*r), cs.bottom.GetR(), cs.bottom.GetG(), cs.bottom.GetB());
        Color border((BYTE)(cs.border.GetA()*r), cs.border.GetR(), cs.border.GetG(), cs.border.GetB());
        Color textCol((BYTE)(cs.text.GetA()*r), cs.text.GetR(), cs.text.GetG(), cs.text.GetB());
        Color sideCol((BYTE)(cs.side.GetA()*r), cs.side.GetR(), cs.side.GetG(), cs.side.GetB());
        Color hi((BYTE)(cs.highlight.GetA()*r), cs.highlight.GetR(), cs.highlight.GetG(), cs.highlight.GetB());
        Color lo = capDarkenColor(border, 0.35f);

        SolidBrush shBrush(Color((int)(r*70), 0, 0, 0));
        Pen shPen(Color((int)(r*70), 0, 0, 0), 1.0f);
        SolidBrush noBrush(Color(0, 0, 0, 0));
        Pen glowPen(Color((int)(r*90), cs.border.GetR(), cs.border.GetG(), cs.border.GetB()),
                (REAL)(cs.borderWidth + 5));
        SolidBrush sideBrush(sideCol);
        Pen sidePen(border, (REAL)cs.borderWidth);
        Pen capPen(border, (REAL)cs.borderWidth);
        Pen hiPen(hi, 1.4f);
        Pen leftPen(hi, 1.0f);
        Pen loPen(Color((BYTE)(lo.GetA()*r), lo.GetR(), lo.GetG(), lo.GetB()), 1.0f);
        SolidBrush capText(textCol);

        // The gradient only varies vertically, and every face has the same
        // top and height, so one brush can serve all chunks.
        REAL faceTop = band.Y + cs.insetY + (cs.bevel ? cs.bevelTop : 0);
        REAL faceH = band.Height - 2*cs.insetY;
        if(faceH < 4) {
            faceH = 4;
        }
        if(cs.bevel) {
            faceH = faceH - cs.bevelTop - cs.bevelBottom;
            if(faceH < 4) {
                faceH = 4;
            }
        }
        LinearGradientBrush grad(RectF(band.X, faceTop, band.Width, faceH),
                top, bottom, LinearGradientModeVertical);

        for(DWORD i = 0; i < labelCount; i++) {
            DWORD vis = (keyLabels[i].reveal < keyLabels[i].length)
                    ? keyLabels[i].reveal : keyLabels[i].length;
            int mouseKind = mouseKinds[i];
            if(vis == 0 && mouseKind == 0) {
                continue;
            }
            const Font* tf = tfs[i];
            RectF cap(xs[i] + 1, band.Y + cs.insetY, ws[i] - 2, band.Height - 2*cs.insetY);
            if(cap.Height < 4) {
                cap.Height = 4;
            }
            REAL radius = cs.radius;
            if(radius > cap.Width/2) {
                radius = cap.Width/2;
            }
            if(radius > cap.Height/2) {
                radius = cap.Height/2;
            }

            if(cs.shadow) {
                RectF sh(cap.X, cap.Y + 2, cap.Width, cap.Height);
                drawLabelFrame(gCanvas, &shPen, &shBrush, sh, radius);
            }
            if(cs.glow) {
                RectF gr(cap.X - 2, cap.Y - 2, cap.Width + 4, cap.Height + 4);
                REAL gr2 = radius + 2;
                if(gr2 > gr.Width/2) {
                    gr2 = gr.Width/2;
                }
                if(gr2 > gr.Height/2) {
                    gr2 = gr.Height/2;
                }
                drawLabelFrame(gCanvas, &glowPen, &noBrush, gr, gr2);
            }

            RectF face = cap;
            if(cs.bevel) {
                face.X = cap.X + cs.bevelSide;
                face.Y = cap.Y + cs.bevelTop;
                face.Width = cap.Width - 2*cs.bevelSide;
                face.Height = cap.Height - cs.bevelTop - cs.bevelBottom;
                if(face.Width < 4) {
                    face.Width = 4;
                }
                if(face.Height < 4) {
                    face.Height = 4;
                }
                // key skirt (the visible side of the keycap)
                drawLabelFrame(gCanvas, &sidePen, &sideBrush, cap, radius);
            }
            REAL faceRadius = radius - (cs.bevel ? cs.bevelSide : 0);
            if(faceRadius < 2) {
                faceRadius = 2;
            }
            if(faceRadius > face.Width/2) {
                faceRadius = face.Width/2;
            }
            if(faceRadius > face.Height/2) {
                faceRadius = face.Height/2;
            }
            drawLabelFrame(gCanvas, &capPen, &grad, face, faceRadius);
            if(cs.bevel) {
                // bright top edge + faint left edge make the face look raised
                REAL hx0 = face.X + faceRadius * 0.7f;
                REAL hx1 = face.X + face.Width - faceRadius * 0.7f;
                if(hx1 > hx0) {
                    gCanvas->DrawLine(&hiPen, hx0, face.Y + 1.3f, hx1, face.Y + 1.3f);
                }
                if(face.Height > 2*faceRadius + 2) {
                    gCanvas->DrawLine(&leftPen, face.X + 1.2f, face.Y + faceRadius,
                            face.X + 1.2f, face.Y + face.Height - faceRadius);
                }
                // dark contact edge under the raised face
                REAL lx0 = face.X + faceRadius * 0.7f;
                REAL lx1 = face.X + face.Width - faceRadius * 0.7f;
                if(lx1 > lx0) {
                    gCanvas->DrawLine(&loPen, lx0, face.Y + face.Height - 1.2f,
                            lx1, face.Y + face.Height - 1.2f);
                }
            }

            if(mouseKind) {
                if(mousePrefixLens[i] > 0) {
                    const Font* pf = tickerFontFor(keyLabels[i].text, mousePrefixLens[i]);
                    REAL glyphW = face.Height * 0.50f;
                    REAL innerGap = face.Height * 0.08f;
                    REAL contentW = mousePrefixWs[i] + innerGap + glyphW;
                    REAL sx = face.X + (face.Width - contentW)/2;
                    if(sx < face.X + 1) {
                        sx = face.X + 1;
                    }
                    gCanvas->SetClip(face);
                    gCanvas->DrawString(keyLabels[i].text, (INT)mousePrefixLens[i], pf,
                            PointF(sx, face.Y + (face.Height - mousePrefixHs[i])/2),
                            &capText);
                    RectF glyphRect(sx + mousePrefixWs[i] + innerGap, face.Y,
                            glyphW, face.Height);
                    drawMouseGlyph(gCanvas, glyphRect, mouseKind, r, textCol);
                    gCanvas->ResetClip();
                } else {
                    drawMouseGlyph(gCanvas, face, mouseKind, r, textCol);
                }
            } else {
                // Clip to the cap so a font/height mismatch can never leak
                // glyphs outside the keycap.
                gCanvas->SetClip(face);
                gCanvas->DrawString(keyLabels[i].text, (INT)vis, tf,
                        PointF(face.X + (face.Width - tws[i])/2,
                               face.Y + (face.Height - ths[i])/2),
                        &capText);
                gCanvas->ResetClip();
            }
        }
    } else {
        for(DWORD i = 0; i < labelCount; i++) {
            DWORD vis = (keyLabels[i].reveal < keyLabels[i].length)
                    ? keyLabels[i].reveal : keyLabels[i].length;
            if(vis == 0) {
                continue;
            }
            gCanvas->DrawString(keyLabels[i].text, (INT)vis, tfs[i],
                    PointF(xs[i] + labelSettings.borderSize, band.Y + labelSettings.borderSize),
                    &textBrushPlus);
        }
    }
}
void updateLabel(int i) {
    if(tickerMode) {
        drawTicker();
        return;
    }
    eraseLabel(i);

    if(keyLabels[i].length > 0) {
        RectF &rc = keyLabels[i].rect;
        REAL r = 1.0f*keyLabels[i].time/labelSettings.fadeDuration;
        r = (r > 1.0f) ? 1.0f : r;
        PointF origin(rc.X, rc.Y);
        gCanvas->MeasureString(keyLabels[i].text, keyLabels[i].length, fontPlus, origin, &rc);
        rc.Width = (rc.Width < labelSettings.cornerSize) ? labelSettings.cornerSize : rc.Width;
        if(alignment) {
            rc.X = canvasSize.cx - rc.Width - labelSettings.borderSize;
        } else {
            rc.X = (REAL)labelSettings.borderSize;
        }
        rc.Height = (rc.Height < labelSettings.cornerSize) ? labelSettings.cornerSize : rc.Height;
        int bgAlpha = (int)(r*labelSettings.bgOpacity), textAlpha = (int)(r*labelSettings.textOpacity), borderAlpha = (int)(r*labelSettings.borderOpacity);
        Pen penPlus(Color::Color(BR(borderAlpha, labelSettings.borderColor)), labelSettings.borderSize+0.0f);
        SolidBrush brushPlus(Color::Color(BR(bgAlpha, labelSettings.bgColor)));
        drawLabelFrame(gCanvas, &penPlus, &brushPlus, rc, (REAL)labelSettings.cornerSize);
        SolidBrush textBrushPlus(Color(BR(textAlpha, labelSettings.textColor)));
        gCanvas->DrawString( keyLabels[i].text,
                keyLabels[i].length,
                fontPlus,
                PointF(rc.X, rc.Y),
                &textBrushPlus);
    }
}

void fadeLastLabel(BOOL whether) {
    if(labelCount > 0) {
        keyLabels[labelCount-1].fade = whether;
    }
}

static int newStrokeCount = 0;
#define SHOWTIMER_INTERVAL 40
static int deferredTime;
WCHAR deferredLabel[64];

static void startFade() {
    if(newStrokeCount > 0) {
        newStrokeCount -= SHOWTIMER_INTERVAL;
    }
    DWORD i = 0;
    BOOL dirty = FALSE;

    if (wcslen(deferredLabel) > 0) {
        // update deferred label if it exists
        if (deferredTime > 0) {
            deferredTime -= SHOWTIMER_INTERVAL;
        } else {
            showText(deferredLabel, 1);
            fadeLastLabel(FALSE);
            deferredLabel[0] = '\0';
        }
    }

    if(tickerMode) {
        DWORD i;
        BOOL revealing = FALSE;
        for(i = 0; i < labelCount; i++) {
            if(keyLabels[i].reveal < keyLabels[i].length) {
                keyLabels[i].reveal++;
                revealing = TRUE;
            }
        }
        if(revealing) {
            // keep the whole line alive while the typewriter animation runs
            for(i = 0; i < labelCount; i++) {
                keyLabels[i].time = labelSettings.lingerTime+labelSettings.fadeDuration;
            }
        } else {
            for(i = 0; i < labelCount; i++) {
                if(keyLabels[i].fade && keyLabels[i].time > 0) {
                    keyLabels[i].time -= SHOWTIMER_INTERVAL;
                    if(keyLabels[i].time < 0) {
                        keyLabels[i].time = 0;
                    }
                }
            }
        }
        // While the line is only being held (fully revealed and not fading)
        // nothing on screen changes, so skip the redraw entirely. This makes
        // idle time almost free even with the 3D keycaps.
        REAL r = tickerOpacity();
        static REAL lastR = -1.0f;
        if(tickerForceRedraw || revealing || r != lastR) {
            tickerForceRedraw = FALSE;
            drawTicker();
            updateLayeredWindow(hMainWnd);
            lastR = r;
        }
        return;
    }

    for(i = 0; i < labelCount; i++) {
        RectF &rt = keyLabels[i].rect;
        if(keyLabels[i].time > (int)labelSettings.fadeDuration) {
            if(keyLabels[i].fade) {
                keyLabels[i].time -= SHOWTIMER_INTERVAL;
            }
        } else if(keyLabels[i].time >= SHOWTIMER_INTERVAL) {
            if(keyLabels[i].fade) {
                keyLabels[i].time -= SHOWTIMER_INTERVAL;
            }
            updateLabel(i);
            dirty = TRUE;
        } else {
            keyLabels[i].time = 0;
            if(keyLabels[i].length){
                eraseLabel(i);
                // erase keyLabels[i].length times to avoid remaining shadow
                keyLabels[i].length--;
                dirty = TRUE;
            }
        }
    }
    if(dirty) {
        updateLayeredWindow(hMainWnd);
    }
}

bool outOfLine(LPCWSTR text) {
    size_t newLen = wcslen(text);
    if(keyLabels[labelCount-1].text+keyLabels[labelCount-1].length+newLen >= textBufferEnd) {
        wcscpy_s(textBuffer, MAXCHARS, keyLabels[labelCount-1].text);
        keyLabels[labelCount-1].text = textBuffer;
    }
    LPWSTR tmp = keyLabels[labelCount-1].text + keyLabels[labelCount-1].length;
    wcscpy_s(tmp, (textBufferEnd-tmp), text);
    RectF box;
    PointF origin(0, 0);
    gCanvas->MeasureString(keyLabels[labelCount-1].text, keyLabels[labelCount-1].length, fontPlus, origin, &box);
    int cx = (int)box.Width+2*labelSettings.cornerSize+labelSettings.borderSize*2;
    bool out = cx >= canvasSize.cx;
    return out;
}
static REAL tickerTextWidth(LPCWSTR text, DWORD len) {
    if(len == 0) {
        return 0;
    }
    RectF box;
    gCanvas->MeasureString(text, (INT)len, tickerFontFor(text, len), PointF(0, 0), &box);
    return box.Width;
}
static REAL tickerMaxWidth() {
    RectF band;
    tickerBandRect(band);
    return band.Width - 2*labelSettings.borderSize;
}
static REAL tickerContentWidth() {
    REAL w = 0;
    for(DWORD i = 0; i < labelCount; i++) {
        w += tickerChunkWidth(keyLabels[i].text, keyLabels[i].length,
                tickerTextWidth(keyLabels[i].text, keyLabels[i].length));
        if(i + 1 < labelCount) {
            w += labelSpacing;
        }
    }
    return w;
}
static void tickerResetLine() {
    labelCount = 0;
    tickerAlloc = textBuffer;
}
static void tickerAddChunk(LPCWSTR text, size_t newLen) {
    if(labelCount > 0) {
        REAL total = tickerContentWidth() + labelSpacing
                   + tickerChunkWidth(text, (DWORD)newLen, tickerTextWidth(text, (DWORD)newLen));
        if(total > tickerMaxWidth()) {
            tickerResetLine();
        }
    }
    if(labelCount >= MAXLABELS || tickerAlloc + newLen + 1 > textBufferEnd) {
        tickerResetLine();
    }
    KeyLabel &kl = keyLabels[labelCount];
    kl.text = tickerAlloc;
    wcscpy_s(kl.text, (size_t)(textBufferEnd - kl.text), text);
    kl.length = (DWORD)newLen;
    kl.reveal = 0;
    kl.measuredLen = (DWORD)-1;
    kl.time = labelSettings.lingerTime+labelSettings.fadeDuration;
    kl.fade = TRUE;
    tickerAlloc += newLen + 1;
    labelCount++;
}
// Splits the ticker into chunks. A new chunk is started when the user pauses
// longer than keyStrokeDelay, when a new kind of event arrives (behavior 1),
// or when the line would reach its left edge.
static void tickerShowText(LPCWSTR text, size_t newLen, int behavior) {
    tickerPruneDead();
    if(behavior == 2 && labelCount > 0) {
        KeyLabel &kl = keyLabels[labelCount-1];
        wcscpy_s(kl.text, (size_t)(textBufferEnd - kl.text), text);
        kl.length = (DWORD)newLen;
        kl.reveal = 0;
        kl.measuredLen = (DWORD)-1;
        tickerAlloc = kl.text + newLen + 1;
    } else if(behavior == 1 || labelCount == 0 || newStrokeCount <= 0
              || (keyIconStyle && tickerIsKeycap(keyLabels[labelCount-1].text, keyLabels[labelCount-1].length))) {
        tickerAddChunk(text, newLen);
    } else {
        KeyLabel &kl = keyLabels[labelCount-1];
        REAL total = tickerContentWidth() + tickerTextWidth(text, (DWORD)newLen);
        LPWSTR tail = kl.text + kl.length;
        if(total > tickerMaxWidth() || tail + newLen + 1 >= textBufferEnd) {
            tickerResetLine();
            tickerAddChunk(text, newLen);
        } else {
            wcscpy_s(tail, (size_t)(textBufferEnd - tail), text);
            kl.length += (DWORD)newLen;
            tickerAlloc = tail + newLen + 1;
        }
    }
    for(DWORD i = 0; i < labelCount; i++) {
        keyLabels[i].time = labelSettings.lingerTime+labelSettings.fadeDuration;
        keyLabels[i].fade = TRUE;
    }
    drawTicker();
}
/*
 * behavior 0: append text to last label
 * behavior 1: create a new label with text
 * behavior 2: replace last label with text
 */
void showText(LPCWSTR text, int behavior = 0) {
    if(!displayEnabled) {
        // Display is hidden: keep processing/sound, but draw nothing.
        return;
    }
    SetWindowPos(hMainWnd,HWND_TOPMOST,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE);
    size_t newLen = wcslen(text);

#ifdef _DEBUG
    if(replayStatus == 0 && capStream) {
        Displayed dp(GetTickCount(), behavior, newLen);
        fwrite(&dp, sizeof(Displayed), 1, capStream);
        fwrite(text, sizeof(WCHAR), newLen, capStream);
        fflush(capStream);
    }
#endif

    DWORD i;
    if (tickerMode) {
        if (behavior == 3) {
            wcscpy_s(deferredLabel, 64, text);
            deferredTime = 120;
            newStrokeCount = labelSettings.keyStrokeDelay;
            return;
        }
        tickerShowText(text, newLen, behavior);
        newStrokeCount = labelSettings.keyStrokeDelay;
        updateLayeredWindow(hMainWnd);
        return;
    }
    if (behavior == 3) {
        wcscpy_s(deferredLabel, 64, text);
        deferredTime = 120;
    } else if (behavior == 2) {
        wcscpy_s(keyLabels[labelCount-1].text, textBufferEnd-keyLabels[labelCount-1].text, text);
        keyLabels[labelCount-1].length = newLen;
    } else if (behavior == 1 || (newStrokeCount <= 0) || outOfLine(text)) {
        for (i = 1; i < labelCount; i++) {
            if(keyLabels[i].time > 0) {
                break;
            }
        }
        for (; i < labelCount; i++) {
            eraseLabel(i-1);
            keyLabels[i-1].text = keyLabels[i].text;
            keyLabels[i-1].length = keyLabels[i].length;
            keyLabels[i-1].time = keyLabels[i].time;
            keyLabels[i-1].rect.X = keyLabels[i].rect.X;
            keyLabels[i-1].fade = TRUE;
            updateLabel(i-1);
            eraseLabel(i);
        }
        if(labelCount > 1) {
            keyLabels[labelCount-1].text = keyLabels[labelCount-2].text + keyLabels[labelCount-2].length;
        }
        if(keyLabels[labelCount-1].text+newLen >= textBufferEnd) {
            keyLabels[labelCount-1].text = textBuffer;
        }
        wcscpy_s(keyLabels[labelCount-1].text, textBufferEnd-keyLabels[labelCount-1].text, text);
        keyLabels[labelCount-1].length = newLen;
    } else {
        LPWSTR tmp = keyLabels[labelCount-1].text + keyLabels[labelCount-1].length;
        if(tmp+newLen >= textBufferEnd) {
            tmp = textBuffer;
            keyLabels[labelCount-1].text = tmp;
            keyLabels[labelCount-1].length = newLen;
        } else {
            keyLabels[labelCount-1].length += newLen;
        }
        wcscpy_s(tmp, (textBufferEnd-tmp), text);
    }
    keyLabels[labelCount-1].time = labelSettings.lingerTime+labelSettings.fadeDuration;
    keyLabels[labelCount-1].fade = TRUE;
    updateLabel(labelCount-1);
    newStrokeCount = labelSettings.keyStrokeDelay;
    updateLayeredWindow(hMainWnd);
}

void updateCanvasSize(const POINT &pt) {
    for(DWORD i = 0; i < labelCount; i ++) {
        if(keyLabels[i].time > 0) {
            eraseLabel(i);
            keyLabels[i].time = 0;
        }
    }
    canvasSize.cy = desktopRect.bottom - desktopRect.top;
    canvasOrigin.y = pt.y - desktopRect.bottom + desktopRect.top;
    canvasSize.cx = pt.x - desktopRect.left;
    canvasOrigin.x = desktopRect.left;

#ifdef _DEBUG
    std::stringstream line;
    line << "desktopRect: {left: " << desktopRect.left << ", top: " <<  desktopRect.top << ", right: " <<  desktopRect.right << ", bottom: " <<  desktopRect.bottom << "};\n";
    line << "canvasSize: {" << canvasSize.cx << "," <<  canvasSize.cy << "};\n";
    line << "canvasOrigin: {" << canvasOrigin.x << "," <<  canvasOrigin.y << "};\n";
    line << "pt: {" << pt.x << "," <<  pt.y << "};\n";
    log(line);
#endif
}
void createCanvas() {
    HDC hdc = GetDC(hMainWnd);
    HDC hdcBuffer = CreateCompatibleDC(hdc);
    HBITMAP hbitmap = CreateCompatibleBitmap(hdc, desktopRect.right - desktopRect.left, desktopRect.bottom - desktopRect.top);
    HBITMAP hBitmapOld = (HBITMAP)SelectObject(hdcBuffer, (HGDIOBJ)hbitmap);
    ReleaseDC(hMainWnd, hdc);
    DeleteObject(hBitmapOld);
    if(gCanvas) {
        delete gCanvas;
    }
    gCanvas = new Graphics(hdcBuffer);
    gCanvas->SetSmoothingMode(SmoothingModeAntiAlias);
    gCanvas->SetTextRenderingHint(TextRenderingHintAntiAlias);
}
void prepareLabels() {
    HDC hdc = GetDC(hMainWnd);
    HFONT hlabelFont = CreateFontIndirect(&labelSettings.font);
    HFONT hFontOld = (HFONT)SelectObject(hdc, hlabelFont);
    DeleteObject(hFontOld);

    if(fontPlus) {
        delete fontPlus;
    }
    fontPlus = new Font(hdc, hlabelFont);

    // Dedicated icon font, so symbol icons render even when the user selected
    // a text font that does not contain them.
    LOGFONT iconLogFont = labelSettings.font;
    iconLogFont.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(iconLogFont.lfFaceName, LF_FACESIZE, L"Segoe UI Symbol");
    if(iconFontPlus) {
        delete iconFontPlus;
    }
    iconFontPlus = new Font(hdc, &iconLogFont);

    // Clean sans font for keyboard-like legends (Ctrl, Enter, Backspace...).
    LOGFONT legendLogFont = labelSettings.font;
    legendLogFont.lfCharSet = DEFAULT_CHARSET;
    legendLogFont.lfWeight = FW_SEMIBOLD;
    wcscpy_s(legendLogFont.lfFaceName, LF_FACESIZE, L"Segoe UI");
    if(legendFontPlus) {
        delete legendFontPlus;
    }
    legendFontPlus = new Font(hdc, &legendLogFont);

    ReleaseDC(hMainWnd, hdc);

    if(tickerMode) {
        // Fonts changed, so every cached substring measurement is stale.
        for(int i = 0; i < MAXLABELS; i++) {
            keyLabels[i].measuredLen = (DWORD)-1;
        }
        tickerLabelHeight = measureTickerLabelHeight();
        sizeTickerCanvas();
        tickerForceRedraw = TRUE;
        gCanvas->Clear(clearColor);
        drawTicker();
        stamp(hWndStamp, branding);
        return;
    }

    RectF box;
    PointF origin(0, 0);
    gCanvas->MeasureString(L"\u263b - TypeLens OFF", 16, fontPlus, origin, &box);
    REAL unitH = box.Height+2*labelSettings.borderSize+labelSpacing;
    labelCount = (desktopRect.bottom - desktopRect.top) / (int)unitH;
    REAL paddingH = (desktopRect.bottom - desktopRect.top) - unitH*labelCount;

    DWORD offset = 0;
    if(labelCount > maximumLines) {
        offset = labelCount-maximumLines;
        labelCount = maximumLines;
    } else if(labelCount == 0) {
        offset = labelCount-1;
        labelCount = 1;
    }

    gCanvas->Clear(clearColor);
    for(DWORD i = 0; i < labelCount; i ++) {
        keyLabels[i].rect.X = (REAL)labelSettings.borderSize;
        keyLabels[i].rect.Y = paddingH + unitH*(i+offset) + labelSpacing + labelSettings.borderSize;
        if(keyLabels[i].time > (int)(labelSettings.lingerTime+labelSettings.fadeDuration)) {
            keyLabels[i].time = labelSettings.lingerTime+labelSettings.fadeDuration;
        }
        if(keyLabels[i].time > 0) {
            updateLabel(i);
        }
    }

    stamp(hWndStamp, branding);
}

void GetWorkAreaByOrigin(const POINT &pt, MONITORINFO &mi) {
    RECT rc = {pt.x-1, pt.y-1, pt.x+1, pt.y+1};
    HMONITOR hMonitor = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    mi.cbSize = sizeof(mi);
    GetMonitorInfo(hMonitor, &mi);
}

void positionOrigin(int action, POINT &pt) {
    if (action == 0) {
        updateCanvasSize(pt);
        sizeTickerCanvas();
        tickerForceRedraw = TRUE;

        MONITORINFO mi;
        GetWorkAreaByOrigin(pt, mi);
        if(mi.rcWork.left != desktopRect.left || mi.rcWork.top != desktopRect.top) {
            CopyMemory(&desktopRect, &mi.rcWork, sizeof(RECT));
            MoveWindow(hMainWnd, desktopRect.left, desktopRect.top, 1, 1, TRUE);
            createCanvas();
            prepareLabels();
        }
#ifdef _DEBUG
        std::stringstream line;
        line << "rcWork: {" << mi.rcWork.left << "," <<  mi.rcWork.top << "," <<  mi.rcWork.right << "," <<  mi.rcWork.bottom << "};\n";
        line << "desktopRect: {" << desktopRect.left << "," <<  desktopRect.top << "," <<  desktopRect.right << "," <<  desktopRect.bottom << "};\n";
        line << "canvasSize: {" << canvasSize.cx << "," <<  canvasSize.cy << "};\n";
        line << "canvasOrigin: {" << canvasOrigin.x << "," <<  canvasOrigin.y << "};\n";
        line << "labelCount: " << labelCount << "\n";
        log(line);
#endif
        WCHAR tmp[256];
        swprintf(tmp, 256, L"%d, %d", pt.x, pt.y);
        showText(tmp, 2);
    } else {
        positioning = FALSE;
        if(tickerMode) {
            pt.x = desktopRect.right;
            pt.y = desktopRect.bottom;
        }
        deskOrigin.x = pt.x;
        deskOrigin.y = pt.y;
        updateCanvasSize(pt);
        sizeTickerCanvas();
        tickerForceRedraw = TRUE;
        clearColor.SetValue(0x007f7f7f);
        gCanvas->Clear(clearColor);
    }
}
BOOL ColorDialog ( HWND hWnd, COLORREF &clr ) {
    DWORD dwCustClrs[16] = {
        RGB(0,0,0),
        RGB(0,0,255),
        RGB(0,255,0),
        RGB(128,255,255),
        RGB(255,0,0),
        RGB(255,0,255),
        RGB(255,255,0),
        RGB(192,192,192),
        RGB(127,127,127),
        RGB(0,0,128),
        RGB(0,128,0),
        RGB(0,255,255),
        RGB(128,0,0),
        RGB(255,0,128),
        RGB(128,128,64),
        RGB(255,255,255)
    };
    CHOOSECOLOR dlgColor;
    dlgColor.lStructSize = sizeof(CHOOSECOLOR);
    dlgColor.hwndOwner = hWnd;
    dlgColor.hInstance = NULL;
    dlgColor.lpTemplateName = NULL;
    dlgColor.rgbResult =  clr;
    dlgColor.lpCustColors =  dwCustClrs;
    dlgColor.Flags = CC_ANYCOLOR|CC_RGBINIT;
    dlgColor.lCustData = 0;
    dlgColor.lpfnHook = NULL;

    if(ChooseColor(&dlgColor)) {
        clr = dlgColor.rgbResult;
    }
    return TRUE;
}
HWND CreateToolTip(HWND hDlg, int toolID, LPWSTR pszText) {
    // Get the window of the tool.
    HWND hwndTool = GetDlgItem(hDlg, toolID);

    // Create the tooltip. g_hInst is the global instance handle.
    HWND hwndTip = CreateWindowEx(NULL, TOOLTIPS_CLASS, NULL,
            WS_POPUP |TTS_ALWAYSTIP | TTS_BALLOON,
            CW_USEDEFAULT, CW_USEDEFAULT,
            CW_USEDEFAULT, CW_USEDEFAULT,
            hDlg, NULL,
            hInstance, NULL);

    if (!hwndTool || !hwndTip) {
        return (HWND)NULL;
    }

    // Associate the tooltip with the tool.
    TOOLINFO toolInfo = { 0 };
    toolInfo.cbSize = sizeof(toolInfo);
    toolInfo.hwnd = hDlg;
    toolInfo.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    toolInfo.uId = (UINT_PTR)hwndTool;
    toolInfo.lpszText = pszText;
    SendMessage(hwndTip, TTM_ADDTOOL, 0, (LPARAM)&toolInfo);

    return hwndTip;
}
void writeSettingInt(LPCTSTR lpKeyName, DWORD dw) {
    WCHAR tmp[256];
    swprintf(tmp, 256, L"%d", dw);
    WritePrivateProfileString(L"KeyCastOW", lpKeyName, tmp, iniFile);
}
static void setSoundMuted(BOOL mute) {
    soundMuted = mute ? TRUE : FALSE;
    writeSettingInt(L"soundMuted", soundMuted);
    if(soundMuted) {
        PlaySoundW(NULL, NULL, 0);
    }
    syncTrayMenuChecks();
    if(hDlgSettings) {
        CheckDlgButton(hDlgSettings, IDC_SOUNDMUTE,
                soundMuted ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(hDlgSettings, IDC_SOUNDTEST),
                soundEnabled && !soundMuted);
        EnableWindow(GetDlgItem(hDlgSettings, IDC_MOUSESOUNDTEST),
                mouseSoundEnabled && !soundMuted);
    }
}
void saveSettings() {
    writeSettingInt(L"keyStrokeDelay", labelSettings.keyStrokeDelay);
    writeSettingInt(L"lingerTime", labelSettings.lingerTime);
    writeSettingInt(L"fadeDuration", labelSettings.fadeDuration);
    writeSettingInt(L"bgColor", labelSettings.bgColor);
    writeSettingInt(L"textColor", labelSettings.textColor);
    WritePrivateProfileStruct(L"KeyCastOW", L"labelFont", (LPVOID)&labelSettings.font, sizeof(labelSettings.font), iniFile);
    writeSettingInt(L"bgOpacity", labelSettings.bgOpacity);
    writeSettingInt(L"textOpacity", labelSettings.textOpacity);
    writeSettingInt(L"borderOpacity", labelSettings.borderOpacity);
    writeSettingInt(L"borderColor", labelSettings.borderColor);
    writeSettingInt(L"borderSize", labelSettings.borderSize);
    writeSettingInt(L"cornerSize", labelSettings.cornerSize);
    writeSettingInt(L"labelSpacing", labelSpacing);
    writeSettingInt(L"maximumLines", maximumLines);
    writeSettingInt(L"offsetX", deskOrigin.x);
    writeSettingInt(L"offsetY", deskOrigin.y);
    writeSettingInt(L"visibleShift", visibleShift);
    writeSettingInt(L"visibleModifier", visibleModifier);
    writeSettingInt(L"mouseCapturing", mouseCapturing);
    writeSettingInt(L"mouseCapturingMod", mouseCapturingMod);
    writeSettingInt(L"trayNumLockIcon", trayNumLockIcon);
    writeSettingInt(L"trayCapsLockIcon", trayCapsLockIcon);
    writeSettingInt(L"keyAutoRepeat", keyAutoRepeat);
    writeSettingInt(L"mergeMouseActions", mergeMouseActions);
    writeSettingInt(L"alignment", alignment);
    writeSettingInt(L"tickerDirection", tickerDirection);
    writeSettingInt(L"tickerVertical", tickerVertical);
    writeSettingInt(L"tickerWidthPercent", tickerWidthPercent);
    writeSettingInt(L"keyIconStyle", keyIconStyle);
    writeSettingInt(L"keyCapStyle", keyCapStyle);
    writeSettingInt(L"keyCap3D", keyCap3D);
    writeSettingInt(L"keyCapUseLabelFont", keyCapUseLabelFont);
    writeSettingInt(L"soundEnabled", soundEnabled);
    writeSettingInt(L"soundMuted", soundMuted);
    WritePrivateProfileString(L"KeyCastOW", L"soundTheme", soundThemeName, iniFile);
    writeSettingInt(L"mouseSoundEnabled", mouseSoundEnabled);
    WritePrivateProfileString(L"KeyCastOW", L"mouseSoundTheme", mouseSoundThemeName, iniFile);
    writeSettingInt(L"statsEnabled", statsGetEnabled());
    writeSettingInt(L"statsByApp", statsGetByApp());
    writeSettingInt(L"statsRetentionMonths", statsGetRetentionMonths());
    writeSettingInt(L"displayEnabled", displayEnabled);
    writeSettingInt(L"onlyCommandKeys", onlyCommandKeys);
    writeSettingInt(L"draggableLabel", draggableLabel);
    if (draggableLabel) {
        SetWindowLong(hMainWnd, GWL_EXSTYLE, GetWindowLong(hMainWnd, GWL_EXSTYLE) & ~WS_EX_TRANSPARENT);
    } else {
        SetWindowLong(hMainWnd, GWL_EXSTYLE, GetWindowLong(hMainWnd, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    }
    writeSettingInt(L"tcModifiers", tcModifiers);
    writeSettingInt(L"tcKey", tcKey);
    WritePrivateProfileString(L"KeyCastOW", L"branding", branding, iniFile);
    WritePrivateProfileString(L"KeyCastOW", L"comboChars", comboChars, iniFile);
}
// Toggles only the on-screen key display. Sound and statistics keep working,
// and the state is persisted so a restart keeps the last choice.
static void setDisplayEnabled(BOOL enabled) {
    if(enabled) {
        displayEnabled = TRUE;
        showText(L"\u263b - 按键显示已开启", 1);
    } else {
        showText(L"\u263b - 按键显示已关闭", 1);
        displayEnabled = FALSE;
    }
    writeSettingInt(L"displayEnabled", displayEnabled);
    syncTrayMenuChecks();
    if(hDlgSettings && IsWindow(hDlgSettings)) {
        CheckDlgButton(hDlgSettings, IDC_SHOWKEYS,
                displayEnabled ? BST_CHECKED : BST_UNCHECKED);
    }
}
void fixDeskOrigin() {
    if(deskOrigin.x > desktopRect.right || deskOrigin.x < desktopRect.left + labelSettings.borderSize) {
        deskOrigin.x = desktopRect.right - labelSettings.borderSize;
    }
    if(deskOrigin.y > desktopRect.bottom || deskOrigin.y < desktopRect.top + labelSettings.borderSize) {
        deskOrigin.y = desktopRect.bottom;
    }
}
void loadSettings() {
    labelSettings.keyStrokeDelay = GetPrivateProfileInt(L"KeyCastOW", L"keyStrokeDelay", 500, iniFile);
    labelSettings.lingerTime = GetPrivateProfileInt(L"KeyCastOW", L"lingerTime", 1200, iniFile);
    labelSettings.fadeDuration = GetPrivateProfileInt(L"KeyCastOW", L"fadeDuration", 310, iniFile);
    labelSettings.bgColor = GetPrivateProfileInt(L"KeyCastOW", L"bgColor", RGB(75, 75, 75), iniFile);
    labelSettings.textColor = GetPrivateProfileInt(L"KeyCastOW", L"textColor", RGB(255, 255, 255), iniFile);
    labelSettings.bgOpacity = GetPrivateProfileInt(L"KeyCastOW", L"bgOpacity", 0, iniFile);
    labelSettings.textOpacity = GetPrivateProfileInt(L"KeyCastOW", L"textOpacity", 255, iniFile);
    labelSettings.borderOpacity = GetPrivateProfileInt(L"KeyCastOW", L"borderOpacity", 0, iniFile);
    labelSettings.borderColor = GetPrivateProfileInt(L"KeyCastOW", L"borderColor", RGB(255, 255, 255), iniFile);
    labelSettings.borderSize = GetPrivateProfileInt(L"KeyCastOW", L"borderSize", 0, iniFile);
    labelSettings.cornerSize = GetPrivateProfileInt(L"KeyCastOW", L"cornerSize", 0, iniFile);
    labelSpacing = GetPrivateProfileInt(L"KeyCastOW", L"labelSpacing", 2, iniFile);
    maximumLines = GetPrivateProfileInt(L"KeyCastOW", L"maximumLines", 10, iniFile);
    if (maximumLines == 0) {
        maximumLines = 1;
    }
    deskOrigin.x = GetPrivateProfileInt(L"KeyCastOW", L"offsetX", 2, iniFile);
    deskOrigin.y = GetPrivateProfileInt(L"KeyCastOW", L"offsetY", 2, iniFile);
    MONITORINFO mi;
    GetWorkAreaByOrigin(deskOrigin, mi);
    CopyMemory(&desktopRect, &mi.rcWork, sizeof(RECT));
    if(tickerMode) {
        // anchor the ticker to the bottom-right of the work area (above taskbar)
        deskOrigin.x = desktopRect.right;
        deskOrigin.y = desktopRect.bottom;
    }
    MoveWindow(hMainWnd, desktopRect.left, desktopRect.top, 1, 1, TRUE);
    fixDeskOrigin();
    visibleShift = GetPrivateProfileInt(L"KeyCastOW", L"visibleShift", 0, iniFile);
    visibleModifier = GetPrivateProfileInt(L"KeyCastOW", L"visibleModifier", 0, iniFile);
    mouseCapturing = GetPrivateProfileInt(L"KeyCastOW", L"mouseCapturing", 1, iniFile);
    mouseCapturingMod = GetPrivateProfileInt(L"KeyCastOW", L"mouseCapturingMod", 0, iniFile);
    trayNumLockIcon = GetPrivateProfileInt(L"KeyCastOW", L"trayNumLockIcon", 0, iniFile) ? TRUE : FALSE;
    trayCapsLockIcon = GetPrivateProfileInt(L"KeyCastOW", L"trayCapsLockIcon", 0, iniFile) ? TRUE : FALSE;
    keyAutoRepeat = GetPrivateProfileInt(L"KeyCastOW", L"keyAutoRepeat", 1, iniFile);
    mergeMouseActions = GetPrivateProfileInt(L"KeyCastOW", L"mergeMouseActions", 1, iniFile);
    alignment = 1; // ticker is always right aligned; legacy setting removed
    tickerDirection = GetPrivateProfileInt(L"KeyCastOW", L"tickerDirection", 0, iniFile);
    if(tickerDirection < 0 || tickerDirection > 1) {
        tickerDirection = 0;
    }
    tickerVertical = GetPrivateProfileInt(L"KeyCastOW", L"tickerVertical", 0, iniFile);
    if(tickerVertical < 0 || tickerVertical > 1) {
        tickerVertical = 0;
    }
    tickerWidthPercent = GetPrivateProfileInt(L"KeyCastOW", L"tickerWidthPercent", 50, iniFile);
    if(tickerWidthPercent < 5) {
        tickerWidthPercent = 5;
    }
    if(tickerWidthPercent > 100) {
        tickerWidthPercent = 100;
    }
    int legacyIconStyle = GetPrivateProfileInt(L"KeyCastOW", L"keyIconStyle", 1, iniFile);
    keyCapStyle = GetPrivateProfileInt(L"KeyCastOW", L"keyCapStyle", legacyIconStyle ? 5 : 0, iniFile);
    if(keyCapStyle < 0 || keyCapStyle > 12) {
        keyCapStyle = 5;
    }
    keyIconStyle = keyCapStyle ? 1 : 0;
    keyCap3D = GetPrivateProfileInt(L"KeyCastOW", L"keyCap3D", 1, iniFile) ? TRUE : FALSE;
    keyCapUseLabelFont = GetPrivateProfileInt(L"KeyCastOW", L"keyCapUseLabelFont", 0, iniFile) ? TRUE : FALSE;
    soundEnabled = GetPrivateProfileInt(L"KeyCastOW", L"soundEnabled", 0, iniFile);
    soundMuted = GetPrivateProfileInt(L"KeyCastOW", L"soundMuted", 0, iniFile) ? TRUE : FALSE;
    GetPrivateProfileString(L"KeyCastOW", L"soundTheme", L"typewriter", soundThemeName, 64, iniFile);
    mouseSoundEnabled = GetPrivateProfileInt(L"KeyCastOW", L"mouseSoundEnabled", 0, iniFile);
    GetPrivateProfileString(L"KeyCastOW", L"mouseSoundTheme", L"typewriter", mouseSoundThemeName, 64, iniFile);
    statsSetEnabled(GetPrivateProfileInt(L"KeyCastOW", L"statsEnabled", 1, iniFile) ? TRUE : FALSE);
    statsSetByApp(GetPrivateProfileInt(L"KeyCastOW", L"statsByApp", 1, iniFile) ? TRUE : FALSE);
    statsSetRetentionMonths(GetPrivateProfileInt(L"KeyCastOW", L"statsRetentionMonths", 0, iniFile));
    displayEnabled = GetPrivateProfileInt(L"KeyCastOW", L"displayEnabled", 1, iniFile) ? TRUE : FALSE;
    onlyCommandKeys = GetPrivateProfileInt(L"KeyCastOW", L"onlyCommandKeys", 0, iniFile);
    draggableLabel = FALSE; // the ticker is click-through now
    SetWindowLong(hMainWnd, GWL_EXSTYLE, GetWindowLong(hMainWnd, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    tcModifiers = GetPrivateProfileInt(L"KeyCastOW", L"tcModifiers", MOD_CONTROL | MOD_ALT, iniFile);
    tcKey = GetPrivateProfileInt(L"KeyCastOW", L"tcKey", 0x42, iniFile);
    branding[0] = L'\0'; // the on-screen hint text has been removed
    GetPrivateProfileString(L"KeyCastOW", L"comboChars", L"<->", comboChars, 4, iniFile);
    memset(&labelSettings.font, 0, sizeof(labelSettings.font));
    labelSettings.font.lfCharSet = ANSI_CHARSET;
    labelSettings.font.lfHeight = -29;
    labelSettings.font.lfPitchAndFamily = VARIABLE_PITCH | FF_SWISS;
    labelSettings.font.lfWeight = FW_NORMAL;
    labelSettings.font.lfOutPrecision = OUT_STROKE_PRECIS;
    labelSettings.font.lfClipPrecision = CLIP_STROKE_PRECIS;
    labelSettings.font.lfQuality = DRAFT_QUALITY;
    wcscpy_s(labelSettings.font.lfFaceName, LF_FACESIZE, TEXT("Arial"));
    GetPrivateProfileStruct(L"KeyCastOW", L"labelFont", &labelSettings.font, sizeof(labelSettings.font), iniFile);
}
// --- settings tabs -------------------------------------------------------
static const int settingsTab0[] = {
    IDC_GRP_DISP_PREVIEW, IDC_PREVIEWAREA,
    IDC_GRP_DISP_KEYCAP, IDC_LBL_KEYCAPSTYLE, IDC_KEYICONSTYLE, IDC_KEYCAPFONT, IDC_KEYCAP3D,
    IDC_GRP_DISP_INPUT, IDC_LBL_DIR, IDC_TICKERDIR, IDC_LBL_POS, IDC_TICKERPOS,
    IDC_TICKERWIDTH_LBL, IDC_TICKERWIDTH,
    IDC_GRP_DISP_TIME, IDC_KEYSTROKEDELAY_LBL, IDC_KEYSTROKEDELAY,
    IDC_LINGERTIME_LBL, IDC_LINGERTIME, IDC_FADEDURATION_LBL, IDC_FADEDURATION
};
static const int settingsTab1[] = {
    IDC_GRP_APP_BG, IDC_GRP_APP_TEXT, IDC_GRP_APP_BORDER, IDC_GRP_APP_OTHER,
    IDC_LBL_BGCOLOR, IDC_BGCOLOR, IDC_BGOPACITY_LBL, IDC_BGOPACITY,
    IDC_LBL_TEXTFONT, IDC_TEXTFONT, IDC_LBL_TEXTCOLOR, IDC_TEXTCOLOR,
    IDC_TEXTOPACITY_LBL, IDC_TEXTOPACITY, IDC_BORDERSIZE_LBL, IDC_BORDERSIZE,
    IDC_LBL_BORDERCOLOR, IDC_BORDERCOLOR, IDC_BORDEROPACITY_LBL, IDC_BORDEROPACITY,
    IDC_LABELSPACING_LBL, IDC_LABELSPACING, IDC_CORNERSIZE_LBL, IDC_CORNERSIZE
};
static const int settingsTab2[] = {
    IDC_GRP_BEHAVIOR_KEYBOARD, IDC_GRP_BEHAVIOR_MOUSE, IDC_GRP_TRAY,
    IDC_VISIBLEMODIFIER, IDC_VISIBLESHIFT,
    IDC_ONLYCOMMANDKEYS, IDC_KEYAUTOREPEAT, IDC_MOUSECAPTURING,
    IDC_MOUSECAPTURINGMOD, IDC_MERGEMOUSEACTIONS,
    IDC_TRAYNUMLOCK, IDC_TRAYCAPSLOCK, IDC_GRP_HOTKEY,
    IDC_LBL_HOTKEY, IDC_TCKEY, IDC_AUTOSTART, IDC_SHOWKEYS
};
static const int settingsTab3[] = {
    IDC_GRP_SOUND, IDC_SOUNDENABLED, IDC_LBL_SOUND_THEME, IDC_SOUNDTHEME,
    IDC_SOUNDTEST, IDC_GRP_MOUSE_SOUND, IDC_MOUSESOUNDENABLED,
    IDC_LBL_MOUSE_SOUND_THEME, IDC_MOUSESOUNDTHEME, IDC_MOUSESOUNDTEST,
    IDC_SOUNDMUTE
};
static const int settingsTab4[] = {
    IDC_GRP_STATS, IDC_STATSENABLED, IDC_STATSByAPP, IDC_STATSOPEN,
    IDC_STATSCLEAR, IDC_LBL_STATS_INFO, IDC_LBL_STATS_RETENTION,
    IDC_STATS_RETENTION
};

static void showControlArray(HWND hwndDlg, const int* ids, int count, BOOL show) {
    for(int i = 0; i < count; i++) {
        HWND h = GetDlgItem(hwndDlg, ids[i]);
        if(h) {
            ShowWindow(h, show ? SW_SHOW : SW_HIDE);
        }
    }
}

static void initSettingsTabs(HWND hwndDlg) {
    HWND hTab = GetDlgItem(hwndDlg, IDC_SETTINGSTAB);
    if(!hTab || TabCtrl_GetItemCount(hTab) > 0) {
        return;
    }
    TCITEM tie;
    memset(&tie, 0, sizeof(tie));
    tie.mask = TCIF_TEXT;
    tie.pszText = (LPWSTR)T(L"显示");
    TabCtrl_InsertItem(hTab, 0, &tie);
    tie.pszText = (LPWSTR)T(L"外观");
    TabCtrl_InsertItem(hTab, 1, &tie);
    tie.pszText = (LPWSTR)T(L"行为");
    TabCtrl_InsertItem(hTab, 2, &tie);
    tie.pszText = (LPWSTR)T(L"音效");
    TabCtrl_InsertItem(hTab, 3, &tie);
    tie.pszText = (LPWSTR)T(L"统计");
    TabCtrl_InsertItem(hTab, 4, &tie);
    SendMessage(hTab, WM_SETFONT, (WPARAM)SendMessage(hwndDlg, WM_GETFONT, 0, 0), TRUE);
}

static void showSettingsTab(HWND hwndDlg, int tab) {
    HWND hTab = GetDlgItem(hwndDlg, IDC_SETTINGSTAB);
    if(!hTab) {
        return;
    }
    if(tab < 0 || tab > 4) {
        tab = 0;
    }
    TabCtrl_SetCurSel(hTab, tab);
    showControlArray(hwndDlg, settingsTab0, _countof(settingsTab0), tab == 0);
    showControlArray(hwndDlg, settingsTab1, _countof(settingsTab1), tab == 1);
    showControlArray(hwndDlg, settingsTab2, _countof(settingsTab2), tab == 2);
    showControlArray(hwndDlg, settingsTab3, _countof(settingsTab3), tab == 3);
    showControlArray(hwndDlg, settingsTab4, _countof(settingsTab4), tab == 4);
    InvalidateRect(hwndDlg, NULL, TRUE);
}

// Size the gray page panel to the tab control's whole page area (including
// its inset borders) so no white page background is left around it.
static void positionPagePanel(HWND hwndDlg) {
    HWND hTab = GetDlgItem(hwndDlg, IDC_SETTINGSTAB);
    HWND hPanel = GetDlgItem(hwndDlg, IDC_PAGEPANEL);
    if(!hTab || !hPanel) {
        return;
    }
    RECT client, item;
    GetClientRect(hTab, &client);
    item.bottom = 24;
    if(TabCtrl_GetItemCount(hTab) > 0) {
        TabCtrl_GetItemRect(hTab, 0, &item);
    }
    RECT rc;
    rc.left = -4;
    rc.top = item.bottom;
    rc.right = client.right + 4;
    rc.bottom = client.bottom + 4;
    MapWindowPoints(hTab, hwndDlg, (LPPOINT)&rc, 2);
    SetWindowPos(hPanel, hTab, rc.left, rc.top,
            rc.right - rc.left, rc.bottom - rc.top, SWP_NOACTIVATE);
}

// --- slider helpers ------------------------------------------------------
static void initSlider(HWND hwndDlg, int id, int minVal, int maxVal, int val) {
    HWND h = GetDlgItem(hwndDlg, id);
    if(!h) {
        return;
    }
    SendMessage(h, TBM_SETRANGE, TRUE, MAKELPARAM(minVal, maxVal));
    int page = (maxVal - minVal) / 10;
    if(page < 1) {
        page = 1;
    }
    SendMessage(h, TBM_SETPAGESIZE, 0, page);
    if(val < minVal) {
        val = minVal;
    }
    if(val > maxVal) {
        val = maxVal;
    }
    SendMessage(h, TBM_SETPOS, TRUE, val);
}

static int getSlider(HWND hwndDlg, int id) {
    return (int)SendDlgItemMessage(hwndDlg, id, TBM_GETPOS, 0, 0);
}

static void updateSliderLabel(HWND hwndDlg, int labelId, LPCWSTR name, int sliderId) {
    WCHAR buf[128];
    swprintf(buf, 128, L"%s: %d", name, getSlider(hwndDlg, sliderId));
    SetDlgItemText(hwndDlg, labelId, buf);
}

static void updateAllSliderLabels(HWND hwndDlg) {
    updateSliderLabel(hwndDlg, IDC_KEYSTROKEDELAY_LBL, T(L"按键延迟(ms)"), IDC_KEYSTROKEDELAY);
    updateSliderLabel(hwndDlg, IDC_LINGERTIME_LBL, T(L"停留时间(ms)"), IDC_LINGERTIME);
    updateSliderLabel(hwndDlg, IDC_FADEDURATION_LBL, T(L"淡出时长(ms)"), IDC_FADEDURATION);
    updateSliderLabel(hwndDlg, IDC_TICKERWIDTH_LBL, T(L"宽度(%)"), IDC_TICKERWIDTH);
    updateSliderLabel(hwndDlg, IDC_BGOPACITY_LBL, T(L"背景不透明度(0-255)"), IDC_BGOPACITY);
    updateSliderLabel(hwndDlg, IDC_TEXTOPACITY_LBL, T(L"文字不透明度(0-255)"), IDC_TEXTOPACITY);
    updateSliderLabel(hwndDlg, IDC_BORDERSIZE_LBL, T(L"边框粗细"), IDC_BORDERSIZE);
    updateSliderLabel(hwndDlg, IDC_BORDEROPACITY_LBL, T(L"边框不透明度(0-255)"), IDC_BORDEROPACITY);
    updateSliderLabel(hwndDlg, IDC_LABELSPACING_LBL, T(L"标签间距"), IDC_LABELSPACING);
    updateSliderLabel(hwndDlg, IDC_CORNERSIZE_LBL, T(L"圆角大小"), IDC_CORNERSIZE);
}

void renderSettingsData(HWND hwndDlg) {
    initSlider(hwndDlg, IDC_KEYSTROKEDELAY, 0, 2000, previewLabelSettings.keyStrokeDelay);
    initSlider(hwndDlg, IDC_LINGERTIME, 0, 5000, previewLabelSettings.lingerTime);
    initSlider(hwndDlg, IDC_FADEDURATION, SHOWTIMER_INTERVAL*5, 2000, previewLabelSettings.fadeDuration);
    initSlider(hwndDlg, IDC_BGOPACITY, 0, 255, previewLabelSettings.bgOpacity);
    initSlider(hwndDlg, IDC_TEXTOPACITY, 0, 255, previewLabelSettings.textOpacity);
    initSlider(hwndDlg, IDC_BORDEROPACITY, 0, 255, previewLabelSettings.borderOpacity);
    initSlider(hwndDlg, IDC_BORDERSIZE, 0, 40, previewLabelSettings.borderSize);
    initSlider(hwndDlg, IDC_CORNERSIZE, 0, 100, previewLabelSettings.cornerSize);
    initSlider(hwndDlg, IDC_LABELSPACING, 0, 100, labelSpacing);
    initSlider(hwndDlg, IDC_TICKERWIDTH, 5, 100, tickerWidthPercent);
    updateAllSliderLabels(hwndDlg);
    CheckDlgButton(hwndDlg, IDC_VISIBLESHIFT, visibleShift ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_VISIBLEMODIFIER, visibleModifier ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_MOUSECAPTURING, mouseCapturing ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_MOUSECAPTURINGMOD, mouseCapturingMod ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_TRAYNUMLOCK, trayNumLockIcon ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_TRAYCAPSLOCK, trayCapsLockIcon ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_AUTOSTART, autoStartEnabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_KEYAUTOREPEAT, keyAutoRepeat ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_MERGEMOUSEACTIONS, mergeMouseActions ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_ONLYCOMMANDKEYS, onlyCommandKeys ? BST_CHECKED : BST_UNCHECKED);
    {
        WORD hkFlags = 0;
        if(tcModifiers & MOD_CONTROL) {
            hkFlags |= HOTKEYF_CONTROL;
        }
        if(tcModifiers & MOD_ALT) {
            hkFlags |= HOTKEYF_ALT;
        }
        if(tcModifiers & MOD_SHIFT) {
            hkFlags |= HOTKEYF_SHIFT;
        }
        SendDlgItemMessage(hwndDlg, IDC_TCKEY, HKM_SETHOTKEY,
                MAKEWORD((BYTE)tcKey, hkFlags), 0);
    }
    ComboBox_SetCurSel(GetDlgItem(hwndDlg, IDC_KEYICONSTYLE), keyCapStyle);
    dlgKeyCap3D = keyCap3D;
    dlgKeyCapUseLabelFont = keyCapUseLabelFont;
    CheckDlgButton(hwndDlg, IDC_KEYCAP3D, keyCap3D ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_KEYCAPFONT, keyCapUseLabelFont ? BST_CHECKED : BST_UNCHECKED);
    syncKeyCap3DControl(hwndDlg);
    ComboBox_SetCurSel(GetDlgItem(hwndDlg, IDC_TICKERDIR), tickerDirection);
    ComboBox_SetCurSel(GetDlgItem(hwndDlg, IDC_TICKERPOS), tickerVertical);
    CheckDlgButton(hwndDlg, IDC_SOUNDENABLED, soundEnabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_MOUSESOUNDENABLED, mouseSoundEnabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_SOUNDMUTE, soundMuted ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_STATSENABLED, statsGetEnabled() ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwndDlg, IDC_STATSByAPP, statsGetByApp() ? BST_CHECKED : BST_UNCHECKED);
    {
        HWND hRet = GetDlgItem(hwndDlg, IDC_STATS_RETENTION);
        if(hRet) {
            if(ComboBox_GetCount(hRet) == 0) {
                ComboBox_AddString(hRet, T(L"永久保留"));
                ComboBox_AddString(hRet, T(L"最近 3 个月"));
                ComboBox_AddString(hRet, T(L"最近 6 个月"));
                ComboBox_AddString(hRet, T(L"最近 1 年"));
            }
            int months = statsGetRetentionMonths();
            int sel = 0;
            if(months == 3) {
                sel = 1;
            } else if(months == 6) {
                sel = 2;
            } else if(months == 12) {
                sel = 3;
            }
            ComboBox_SetCurSel(hRet, sel);
        }
    }
    CheckDlgButton(hwndDlg, IDC_SHOWKEYS, displayEnabled ? BST_CHECKED : BST_UNCHECKED);
    {
        WCHAR info[512];
        LPCWSTR dir = statsDataPath();
        if(dir && dir[0]) {
            swprintf_s(info, T(L"数据目录：%s（按月分片保存）"), dir);
        } else {
            wcscpy_s(info, T(L"数据文件不可写，统计数据只在本次运行中保留。"));
        }
        SetDlgItemText(hwndDlg, IDC_LBL_STATS_INFO, info);
    }
    refreshSoundThemeCombo(hwndDlg);
    EnableWindow(GetDlgItem(hwndDlg, IDC_SOUNDTHEME), soundEnabled);
    EnableWindow(GetDlgItem(hwndDlg, IDC_SOUNDTEST), soundEnabled && !soundMuted);
    EnableWindow(GetDlgItem(hwndDlg, IDC_MOUSESOUNDTHEME), mouseSoundEnabled);
    EnableWindow(GetDlgItem(hwndDlg, IDC_MOUSESOUNDTEST), mouseSoundEnabled && !soundMuted);
}
void getLabelSettings(HWND hwndDlg, LabelSettings &lblSettings) {
    lblSettings.keyStrokeDelay = getSlider(hwndDlg, IDC_KEYSTROKEDELAY);
    lblSettings.lingerTime = getSlider(hwndDlg, IDC_LINGERTIME);
    lblSettings.fadeDuration = getSlider(hwndDlg, IDC_FADEDURATION);
    if(lblSettings.fadeDuration < SHOWTIMER_INTERVAL*5) {
        lblSettings.fadeDuration = SHOWTIMER_INTERVAL*5;
    }
    lblSettings.bgOpacity = getSlider(hwndDlg, IDC_BGOPACITY);
    lblSettings.bgOpacity = min(lblSettings.bgOpacity, 255);
    lblSettings.textOpacity = getSlider(hwndDlg, IDC_TEXTOPACITY);
    lblSettings.textOpacity = min(lblSettings.textOpacity, 255);
    lblSettings.borderOpacity = getSlider(hwndDlg, IDC_BORDEROPACITY);
    lblSettings.borderOpacity = min(lblSettings.borderOpacity, 255);
    lblSettings.borderSize = getSlider(hwndDlg, IDC_BORDERSIZE);
    lblSettings.cornerSize = getSlider(hwndDlg, IDC_CORNERSIZE);
}
DWORD previewTime = 0;
#define PREVIEWTIMER_INTERVAL 5
// Returns the cap style for a given combo selection without disturbing the
// live ticker settings.
static TickerCapStyle getTickerCapStyleFor(int style, BOOL use3D, BOOL useLabelFont) {
    int savedStyle = keyCapStyle;
    BOOL saved3D = keyCap3D;
    BOOL savedFont = keyCapUseLabelFont;
    LabelSettings savedSettings = labelSettings;
    keyCapStyle = style;
    keyCap3D = use3D;
    keyCapUseLabelFont = useLabelFont;
    labelSettings = previewLabelSettings;
    TickerCapStyle cs = getTickerCapStyle();
    keyCapStyle = savedStyle;
    keyCap3D = saved3D;
    keyCapUseLabelFont = savedFont;
    labelSettings = savedSettings;
    return cs;
}
static void drawPreviewCap(Graphics* g, RectF cap, const TickerCapStyle& cs, REAL r, const Font* font, LPCWSTR text) {
    REAL radius = cs.radius;
    if(radius > cap.Width/2) {
        radius = cap.Width/2;
    }
    if(radius > cap.Height/2) {
        radius = cap.Height/2;
    }
    RectF sh(cap.X, cap.Y + 2, cap.Width, cap.Height);
    SolidBrush shBrush(Color((int)(r*70), 0, 0, 0));
    Pen shPen(Color((int)(r*70), 0, 0, 0), 1.0f);
    drawLabelFrame(g, &shPen, &shBrush, sh, radius);

    Color top((BYTE)(cs.top.GetA()*r), cs.top.GetR(), cs.top.GetG(), cs.top.GetB());
    Color bottom((BYTE)(cs.bottom.GetA()*r), cs.bottom.GetR(), cs.bottom.GetG(), cs.bottom.GetB());
    Color border((BYTE)(cs.border.GetA()*r), cs.border.GetR(), cs.border.GetG(), cs.border.GetB());
    Color textCol((BYTE)(cs.text.GetA()*r), cs.text.GetR(), cs.text.GetG(), cs.text.GetB());

    RectF face = cap;
    if(cs.bevel) {
        face.X = cap.X + cs.bevelSide;
        face.Y = cap.Y + cs.bevelTop;
        face.Width = cap.Width - 2*cs.bevelSide;
        face.Height = cap.Height - cs.bevelTop - cs.bevelBottom;
        if(face.Width < 4) {
            face.Width = 4;
        }
        if(face.Height < 4) {
            face.Height = 4;
        }
        Color sideCol((BYTE)(cs.side.GetA()*r), cs.side.GetR(), cs.side.GetG(), cs.side.GetB());
        SolidBrush sideBrush(sideCol);
        Pen sidePen(border, (REAL)cs.borderWidth);
        drawLabelFrame(g, &sidePen, &sideBrush, cap, radius);
    }
    REAL faceRadius = radius - (cs.bevel ? cs.bevelSide : 0);
    if(faceRadius < 2) {
        faceRadius = 2;
    }
    if(faceRadius > face.Width/2) {
        faceRadius = face.Width/2;
    }
    if(faceRadius > face.Height/2) {
        faceRadius = face.Height/2;
    }
    LinearGradientBrush grad(PointF(face.X, face.Y), PointF(face.X, face.Y + face.Height), top, bottom);
    Pen capPen(border, (REAL)cs.borderWidth);
    drawLabelFrame(g, &capPen, &grad, face, faceRadius);
    if(cs.bevel) {
        Color hi((BYTE)(cs.highlight.GetA()*r), cs.highlight.GetR(), cs.highlight.GetG(), cs.highlight.GetB());
        Pen hiPen(hi, 1.4f);
        REAL hx0 = face.X + faceRadius * 0.7f;
        REAL hx1 = face.X + face.Width - faceRadius * 0.7f;
        if(hx1 > hx0) {
            g->DrawLine(&hiPen, hx0, face.Y + 1.3f, hx1, face.Y + 1.3f);
        }
        if(face.Height > 2*faceRadius + 2) {
            Pen leftPen(hi, 1.0f);
            g->DrawLine(&leftPen, face.X + 1.2f, face.Y + faceRadius,
                    face.X + 1.2f, face.Y + face.Height - faceRadius);
        }
        Color lo = capDarkenColor(border, 0.35f);
        Pen loPen(Color((BYTE)(lo.GetA()*r), lo.GetR(), lo.GetG(), lo.GetB()), 1.0f);
        if(hx1 > hx0) {
            g->DrawLine(&loPen, hx0, face.Y + face.Height - 1.2f, hx1, face.Y + face.Height - 1.2f);
        }
    }
    int len = (int)wcslen(text);
    RectF box;
    g->MeasureString(text, len, font, PointF(0, 0), &box);
    SolidBrush tbrush(textCol);
    g->SetClip(face);
    g->DrawString(text, len, font,
            PointF(face.X + (face.Width - box.Width)/2, face.Y + (face.Height - box.Height)/2),
            &tbrush);
    g->ResetClip();
}
static void previewLabel() {
    HWND hPreview = GetDlgItem(hDlgSettings, IDC_PREVIEWAREA);
    if(!hPreview || !IsWindowVisible(hPreview)) {
        return;
    }
    RECT rt;
    GetClientRect(hPreview, &rt);
    int rtWidth = rt.right;
    int rtHeight = rt.bottom;

    getLabelSettings(hDlgSettings, previewLabelSettings);
    DWORD mg = previewLabelSettings.lingerTime+previewLabelSettings.fadeDuration+600;
    double r;
    if(previewTime < PREVIEWTIMER_INTERVAL || previewTime > mg) {
        previewTime = mg - 600; // start in the fully visible phase
    }
    if(previewTime > mg-600) {
        previewTime -= PREVIEWTIMER_INTERVAL;
        r = 0;
    }
    else if(previewTime > previewLabelSettings.fadeDuration) {
        r = 1;
        previewTime -= PREVIEWTIMER_INTERVAL;
    } else if(previewTime >= PREVIEWTIMER_INTERVAL) {
        previewTime -= PREVIEWTIMER_INTERVAL;
        r = 1.0*previewTime/previewLabelSettings.fadeDuration;
    }
    // The preview used to be repainted on every 5 ms timer tick. Creating a
    // bitmap/font and drawing the 3D cap 200 times per second was pure
    // overhead; ~30 fps looks identical here.
    static DWORD lastPreviewRender = 0;
    DWORD previewNow = GetTickCount();
    if(lastPreviewRender != 0 && previewNow - lastPreviewRender < 30) {
        return;
    }
    lastPreviewRender = previewNow;
    HDC hdc = GetDC(hPreview);
    RectF rc(0, 0, (REAL)rtWidth, (REAL)rtHeight);
    HDC memDC = ::CreateCompatibleDC(hdc);
    HBITMAP memBitmap = ::CreateCompatibleBitmap(hdc, (int)rc.Width, (int)rc.Height);
    ::SelectObject(memDC,memBitmap);
    // Clear the off-screen bitmap with the dialog background. Without this the
    // transparent parts of the label preview (opacity 0) show up as black.
    RECT previewBg = {0, 0, rtWidth, rtHeight};
    FillRect(memDC, &previewBg, GetSysColorBrush(COLOR_BTNFACE));
    Graphics g(memDC);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);

    WCHAR text[] = L"BH";
    HFONT hFont = CreateFontIndirect(&previewLabelSettings.font);
    SelectObject(memDC, hFont);
    Font font(memDC, hFont);

    // Mirror the ticker: keycap text uses the fixed keyboard legend font
    // unless the user enabled "keycap text follows the font settings".
    LOGFONT previewLegendFont = previewLabelSettings.font;
    previewLegendFont.lfCharSet = DEFAULT_CHARSET;
    previewLegendFont.lfWeight = FW_SEMIBOLD;
    wcscpy_s(previewLegendFont.lfFaceName, LF_FACESIZE, L"Segoe UI");
    HFONT hLegendFont = CreateFontIndirect(&previewLegendFont);
    Font legendFont(memDC, hLegendFont);

    PointF origin(rc.X+previewLabelSettings.borderSize, rc.Y+previewLabelSettings.borderSize);
    g.MeasureString(text, 2, &font, origin, &rc);

    rc.X += (rtWidth-(int)rc.Width)/2-previewLabelSettings.borderSize;
    rc.Y += (rtHeight-(int)rc.Height)/2-previewLabelSettings.borderSize;
    origin.X = rc.X;
    origin.Y = rc.Y;

    int style = ComboBox_GetCurSel(GetDlgItem(hDlgSettings, IDC_KEYICONSTYLE));
    if(style > 0) {
        BOOL use3D = (BST_CHECKED == IsDlgButtonChecked(hDlgSettings, IDC_KEYCAP3D));
        BOOL useLabelFont = (BST_CHECKED == IsDlgButtonChecked(hDlgSettings, IDC_KEYCAPFONT));
        TickerCapStyle cs = getTickerCapStyleFor(style, use3D, useLabelFont);
        REAL pad = (REAL)previewLabelSettings.borderSize;
        if(pad < 6) {
            pad = 6;
        }
        RectF cap(rc.X - pad, rc.Y - pad, rc.Width + 2*pad, rc.Height + 2*pad);
        drawPreviewCap(&g, cap, cs, (REAL)r, useLabelFont ? &font : &legendFont, text);
    } else {
        int bgAlpha = (int)(r*previewLabelSettings.bgOpacity), textAlpha = (int)(r*previewLabelSettings.textOpacity), borderAlpha = (int)(r*previewLabelSettings.borderOpacity);
        Pen penPlus(Color::Color(BR(borderAlpha, previewLabelSettings.borderColor)), previewLabelSettings.borderSize+0.0f);
        SolidBrush brushPlus(Color::Color(BR(bgAlpha, previewLabelSettings.bgColor)));
        drawLabelFrame(&g, &penPlus, &brushPlus, rc, (REAL)previewLabelSettings.cornerSize);
        SolidBrush textBrushPlus(Color(BR(textAlpha, previewLabelSettings.textColor)));
        g.DrawString(text, wcslen(text), &font, origin, &textBrushPlus);
    }
    {
        Pen previewBorder(Color(200, 200, 200));
        g.DrawRectangle(&previewBorder, 0, 0, rtWidth - 1, rtHeight - 1);
    }
    BitBlt(hdc, 0, 0, rtWidth, rtHeight, memDC, 0,0, SRCCOPY);
    DeleteDC(memDC);
    DeleteObject(memBitmap);
    DeleteObject(hFont);
    DeleteObject(hLegendFont);
    ReleaseDC(hPreview, hdc);
}

// Give the settings/statistics/about dialogs the app icon in their title bar.
static void setDialogIcon(HWND hwndDlg) {
    static HICON iconBig = NULL;
    static HICON iconSmall = NULL;
    if(!iconBig) {
        iconBig = (HICON)LoadImageW(hInstance, MAKEINTRESOURCE(IDI_ICON1),
                IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                LR_DEFAULTCOLOR);
    }
    if(!iconSmall) {
        iconSmall = (HICON)LoadImageW(hInstance, MAKEINTRESOURCE(IDI_ICON1),
                IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                LR_DEFAULTCOLOR);
    }
    if(iconBig) {
        SendMessage(hwndDlg, WM_SETICON, ICON_BIG, (LPARAM)iconBig);
    }
    if(iconSmall) {
        SendMessage(hwndDlg, WM_SETICON, ICON_SMALL, (LPARAM)iconSmall);
    }
}

BOOL CALLBACK SettingsWndProc(HWND hwndDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_INITDIALOG:
            {
                setDialogIcon(hwndDlg);
                renderSettingsData(hwndDlg);
                initSettingsTabs(hwndDlg);
                positionPagePanel(hwndDlg);
                showSettingsTab(hwndDlg, 0);
                GetWindowRect(hwndDlg, &settingsDlgRect);
                {
                    int dw = settingsDlgRect.right - settingsDlgRect.left;
                    int dh = settingsDlgRect.bottom - settingsDlgRect.top;
                    int x = desktopRect.left + ((desktopRect.right - desktopRect.left) - dw)/2;
                    int y = desktopRect.top + ((desktopRect.bottom - desktopRect.top) - dh) * 45 / 100;
                    SetWindowPos(hwndDlg, 0, x, y, 0, 0, SWP_NOSIZE);
                }
                GetWindowRect(hwndDlg, &settingsDlgRect);
                CreateToolTip(hwndDlg, IDC_KEYICONSTYLE, (LPWSTR)T(L"文本：显示中文按键名；其余选项用彩色圆角键帽显示特殊键和鼠标动作。"));
                CreateToolTip(hwndDlg, IDC_SOUNDTHEME, (LPWSTR)T(L"选择按键音效主题。音效文件位于程序目录的 sound 文件夹，可自行添加同名文件夹扩展。"));
                CreateToolTip(hwndDlg, IDC_TCKEY, (LPWSTR)T(L"点击后按下组合键即可设置显示开关快捷键（例如 Alt + B）。"));
                CreateToolTip(hwndDlg, IDC_TICKERWIDTH, (LPWSTR)T(L"拖动滑块设置 5-100，表示输入条占屏幕可用宽度的百分比。"));
                CreateToolTip(hwndDlg, IDC_KEYCAPFONT, (LPWSTR)T(L"勾选后键帽文字使用「选择字体」里的字体、粗细和「文字颜色」；不勾选则保持键盘印字效果。"));
                CreateToolTip(hwndDlg, IDC_KEYCAP3D, (LPWSTR)T(L"为键帽添加立体浮雕效果。立体键帽样式已内置立体效果，因此该开关会自动勾选并禁用。"));
                HWND hStyle = GetDlgItem(hwndDlg, IDC_KEYICONSTYLE);
                ComboBox_ResetContent(hStyle);
                ComboBox_InsertString(hStyle, 0, T(L"文本"));
                ComboBox_InsertString(hStyle, 1, T(L"简约键帽"));
                ComboBox_InsertString(hStyle, 2, T(L"Cherry 键帽"));
                ComboBox_InsertString(hStyle, 3, T(L"OEM 键帽"));
                ComboBox_InsertString(hStyle, 4, T(L"SA 球帽"));
                ComboBox_InsertString(hStyle, 5, T(L"苹果键帽"));
                ComboBox_InsertString(hStyle, 6, T(L"霓虹键帽"));
                ComboBox_InsertString(hStyle, 7, T(L"自定义"));
                ComboBox_InsertString(hStyle, 8, T(L"立体灰"));
                ComboBox_InsertString(hStyle, 9, T(L"立体黑"));
                ComboBox_InsertString(hStyle, 10, T(L"复古米白"));
                ComboBox_InsertString(hStyle, 11, T(L"金属蓝"));
                ComboBox_InsertString(hStyle, 12, T(L"糖果立体"));
                ComboBox_SetCurSel(hStyle, keyCapStyle);
                syncKeyCap3DControl(hwndDlg);
                HWND hDir = GetDlgItem(hwndDlg, IDC_TICKERDIR);
                ComboBox_ResetContent(hDir);
                ComboBox_InsertString(hDir, 0, T(L"从右侧"));
                ComboBox_InsertString(hDir, 1, T(L"从左侧"));
                ComboBox_SetCurSel(hDir, tickerDirection);
                HWND hPos = GetDlgItem(hwndDlg, IDC_TICKERPOS);
                ComboBox_ResetContent(hPos);
                ComboBox_InsertString(hPos, 0, T(L"下方"));
                ComboBox_InsertString(hPos, 1, T(L"上方"));
                ComboBox_SetCurSel(hPos, tickerVertical);
            }
            return TRUE;
        case WM_HSCROLL:
            updateAllSliderLabels(hwndDlg);
            return TRUE;
        case WM_CTLCOLORSTATIC:
            // All static controls (labels, group boxes, the page panel and the
            // preview frame) live on the dialog face colour.
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        case WM_NOTIFY:
            if(((LPNMHDR)lParam)->idFrom == IDC_SETTINGSTAB &&
               ((LPNMHDR)lParam)->code == TCN_SELCHANGE) {
                showSettingsTab(hwndDlg, TabCtrl_GetCurSel(GetDlgItem(hwndDlg, IDC_SETTINGSTAB)));
            }
            return TRUE;
        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case IDC_KEYICONSTYLE:
                    if(HIWORD(wParam) == CBN_SELCHANGE) {
                        syncKeyCap3DControl(hwndDlg);
                    }
                    return TRUE;
                case IDC_KEYCAP3D:
                    // Disabled switches never send BN_CLICKED, so this only
                    // records edits that the user is actually allowed to make.
                    dlgKeyCap3D = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_KEYCAP3D));
                    return TRUE;
                case IDC_KEYCAPFONT:
                    dlgKeyCapUseLabelFont = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_KEYCAPFONT));
                    return TRUE;
                case IDC_TEXTFONT:
                    {
                        CHOOSEFONT cf ;
                        cf.lStructSize    = sizeof (CHOOSEFONT) ;
                        cf.hwndOwner      = hwndDlg ;
                        cf.hDC            = NULL ;
                        cf.lpLogFont      = &previewLabelSettings.font ;
                        cf.iPointSize     = 0 ;
                        cf.Flags          = CF_INITTOLOGFONTSTRUCT | CF_SCREENFONTS | CF_EFFECTS ;
                        cf.rgbColors      = 0 ;
                        cf.lCustData      = 0 ;
                        cf.lpfnHook       = NULL ;
                        cf.lpTemplateName = NULL ;
                        cf.hInstance      = NULL ;
                        cf.lpszStyle      = NULL ;
                        cf.nFontType      = 0 ;               // Returned from ChooseFont
                        cf.nSizeMin       = 0 ;
                        cf.nSizeMax       = 0 ;

                        if(ChooseFont (&cf)) {
                            prepareLabels();
                            saveSettings();
                        }
                    }
                    return TRUE;
                case IDC_TEXTCOLOR:
                    if( ColorDialog(hwndDlg, previewLabelSettings.textColor) ) {
                        prepareLabels();
                        saveSettings();
                    }
                    return TRUE;
                case IDC_BGCOLOR:
                    if( ColorDialog(hwndDlg, previewLabelSettings.bgColor) ) {
                        prepareLabels();
                        saveSettings();
                    }
                    return TRUE;
                case IDC_BORDERCOLOR:
                    if( ColorDialog(hwndDlg, previewLabelSettings.borderColor) ) {
                        prepareLabels();
                        saveSettings();
                    }
                    return TRUE;
                case IDC_SOUNDENABLED:
                    {
                        BOOL en = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_SOUNDENABLED));
                        EnableWindow(GetDlgItem(hwndDlg, IDC_SOUNDTHEME), en);
                        EnableWindow(GetDlgItem(hwndDlg, IDC_SOUNDTEST), en && !soundMuted);
                    }
                    return TRUE;
                case IDC_TRAYNUMLOCK:
                    trayNumLockIcon = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_TRAYNUMLOCK));
                    writeSettingInt(L"trayNumLockIcon", trayNumLockIcon);
                    updateTrayLockIcons(TRUE);
                    return TRUE;
                case IDC_TRAYCAPSLOCK:
                    trayCapsLockIcon = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_TRAYCAPSLOCK));
                    writeSettingInt(L"trayCapsLockIcon", trayCapsLockIcon);
                    updateTrayLockIcons(TRUE);
                    return TRUE;
                case IDC_AUTOSTART:
                    {
                        BOOL en = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_AUTOSTART));
                        if(!setAutoStart(en)) {
                            CheckDlgButton(hwndDlg, IDC_AUTOSTART,
                                    en ? BST_UNCHECKED : BST_CHECKED);
                            MessageBox(hwndDlg, T(L"无法修改开机启动项。"), L"TypeLens",
                                    MB_OK | MB_ICONWARNING);
                        } else {
                            syncTrayMenuChecks();
                        }
                    }
                    return TRUE;
                case IDC_SOUNDMUTE:
                    setSoundMuted(BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_SOUNDMUTE));
                    return TRUE;
                case IDC_STATSOPEN:
                    showStatsDialog();
                    return TRUE;
                case IDC_STATSCLEAR:
                    if(MessageBox(hwndDlg, T(L"确定清空所有统计数据吗？此操作不可恢复。"),
                            L"TypeLens 统计", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        statsClear();
                        refreshStatsWindow();
                    }
                    return TRUE;
                case IDC_SOUNDTEST:
                    {
                        int sel = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_SOUNDTHEME));
                        if(sel >= 0 && sel < soundThemeListCount) {
                            previewSoundTheme(soundThemeList[sel]);
                        }
                    }
                    return TRUE;
                case IDC_MOUSESOUNDENABLED:
                    {
                        BOOL en = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_MOUSESOUNDENABLED));
                        EnableWindow(GetDlgItem(hwndDlg, IDC_MOUSESOUNDTHEME), en);
                        EnableWindow(GetDlgItem(hwndDlg, IDC_MOUSESOUNDTEST), en && !soundMuted);
                    }
                    return TRUE;
                case IDC_MOUSESOUNDTEST:
                    {
                        int sel = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_MOUSESOUNDTHEME));
                        if(sel >= 0 && sel < soundThemeListCount) {
                            previewMouseSoundTheme(soundThemeList[sel]);
                        }
                    }
                    return TRUE;
                case IDC_RESTOREDEFAULTS:
                    if(MessageBox(hwndDlg, T(L"确定恢复所有设置为默认值吗？"), T(L"恢复默认"),
                            MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        DeleteFile(iniFile);
                        loadSettings();
                        CopyMemory(&previewLabelSettings, &labelSettings, sizeof(previewLabelSettings));
                        renderSettingsData(hwndDlg);
                        updateCanvasSize(deskOrigin);
                        createCanvas();
                        prepareLabels();
                        UnregisterHotKey(NULL, 1);
                        if(tcModifiers != 0 && tcKey != 0) {
                            RegisterHotKey(NULL, 1, tcModifiers | MOD_NOREPEAT, tcKey);
                        }
                        saveSettings();
                        updateTrayLockIcons(TRUE);
                        showSettingsTab(hwndDlg, 0);
                    }
                    return TRUE;
                case IDOK:
                    getLabelSettings(hwndDlg, previewLabelSettings);
                    labelSettings = previewLabelSettings;
                    labelSpacing = getSlider(hwndDlg, IDC_LABELSPACING);
                    if(labelSpacing > (DWORD)(desktopRect.bottom - desktopRect.top)/3) {
                        labelSpacing = (DWORD)(desktopRect.bottom - desktopRect.top)/3;
                    }
                    visibleShift = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_VISIBLESHIFT));
                    visibleModifier = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_VISIBLEMODIFIER));
                    mouseCapturing = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_MOUSECAPTURING));
                    mouseCapturingMod = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_MOUSECAPTURINGMOD));
                    keyAutoRepeat = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_KEYAUTOREPEAT));
                    mergeMouseActions = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_MERGEMOUSEACTIONS));
                    trayNumLockIcon = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_TRAYNUMLOCK));
                    trayCapsLockIcon = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_TRAYCAPSLOCK));
                    onlyCommandKeys = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_ONLYCOMMANDKEYS));
                    {
                        WORD hk = (WORD)SendDlgItemMessage(hwndDlg, IDC_TCKEY, HKM_GETHOTKEY, 0, 0);
                        BYTE hkFlags = HIBYTE(hk);
                        BYTE hkVk = LOBYTE(hk);
                        UINT mods = 0;
                        if(hkFlags & HOTKEYF_CONTROL) {
                            mods |= MOD_CONTROL;
                        }
                        if(hkFlags & HOTKEYF_ALT) {
                            mods |= MOD_ALT;
                        }
                        if(hkFlags & HOTKEYF_SHIFT) {
                            mods |= MOD_SHIFT;
                        }
                        UnregisterHotKey(NULL, 1);
                        if(mods != 0 && hkVk != 0) {
                            tcModifiers = mods;
                            tcKey = hkVk;
                            if(!RegisterHotKey(NULL, 1, tcModifiers | MOD_NOREPEAT, tcKey)) {
                                MessageBox(NULL, T(L"无法注册快捷键，请到设置中重新定义显示开关的快捷键。"), T(L"警告"), MB_OK|MB_ICONWARNING);
                            }
                        } else {
                            tcModifiers = 0;
                        }
                    }
                    keyCapStyle = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_KEYICONSTYLE));
                    if(keyCapStyle < 0 || keyCapStyle > 12) {
                        keyCapStyle = 0;
                    }
                    keyIconStyle = keyCapStyle ? 1 : 0;
                    // Only commit the switches for styles where they are editable.
                    // For text the font switch is only a visual "always on"; for
                    // the dedicated 3D presets the saved 3D choice is preserved.
                    if(keyCapStyle >= 1 && keyCapStyle <= 7) {
                        keyCap3D = dlgKeyCap3D;
                    }
                    if(keyCapStyle >= 1) {
                        keyCapUseLabelFont = dlgKeyCapUseLabelFont;
                    }
                    tickerDirection = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_TICKERDIR));
                    if(tickerDirection < 0 || tickerDirection > 1) {
                        tickerDirection = 0;
                    }
                    tickerVertical = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_TICKERPOS));
                    if(tickerVertical < 0 || tickerVertical > 1) {
                        tickerVertical = 0;
                    }
                    tickerWidthPercent = getSlider(hwndDlg, IDC_TICKERWIDTH);
                    if(tickerWidthPercent < 5) {
                        tickerWidthPercent = 5;
                    }
                    if(tickerWidthPercent > 100) {
                        tickerWidthPercent = 100;
                    }
                    soundEnabled = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_SOUNDENABLED));
                    {
                        int sel = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_SOUNDTHEME));
                        if(sel >= 0 && sel < soundThemeListCount) {
                            wcscpy_s(soundThemeName, soundThemeList[sel]);
                        }
                    }
                    mouseSoundEnabled = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_MOUSESOUNDENABLED));
                    {
                        int sel = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_MOUSESOUNDTHEME));
                        if(sel >= 0 && sel < soundThemeListCount) {
                            wcscpy_s(mouseSoundThemeName, soundThemeList[sel]);
                        }
                    }
                    statsSetEnabled(BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_STATSENABLED));
                    statsSetByApp(BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_STATSByAPP));
                    {
                        HWND hRet = GetDlgItem(hwndDlg, IDC_STATS_RETENTION);
                        int sel = hRet ? ComboBox_GetCurSel(hRet) : 0;
                        int months = 0;
                        if(sel == 1) {
                            months = 3;
                        } else if(sel == 2) {
                            months = 6;
                        } else if(sel == 3) {
                            months = 12;
                        }
                        statsSetRetentionMonths(months);
                        statsApplyRetention();
                    }
                    displayEnabled = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_SHOWKEYS));
                    prepareLabels();
                    saveSettings();
                    updateTrayLockIcons(TRUE);
                case IDCANCEL:
                    ShowWindow(hwndDlg, SW_HIDE);
                    previewTimer.Stop();
                    return TRUE;
            }
            break;
        case WM_APP_LANG_RESTART:
            MessageBoxW(hwndDlg, T(L"语言将在重启 TypeLens 后生效。"),
                    L"TypeLens", MB_OK | MB_ICONINFORMATION);
            return TRUE;
        case WM_CLOSE:
            ShowWindow(hwndDlg, SW_HIDE);
            previewTimer.Stop();
            return TRUE;
    }
    return FALSE;
}
LRESULT CALLBACK DraggableWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    static POINT s_last_mouse;
    switch(message)
    {
        // hold mouse to move
        case WM_LBUTTONDOWN:
            SetCapture(hWnd);
            GetCursorPos(&s_last_mouse);
            showTimer.Stop();
            break;
        case WM_MOUSEMOVE:
            if (GetCapture()==hWnd)
            {
                POINT p;
                GetCursorPos(&p);
                int dx= p.x - s_last_mouse.x;
                int dy= p.y - s_last_mouse.y;
                if (dx||dy)
                {
                    s_last_mouse=p;
                    RECT r;
                    GetWindowRect(hWnd,&r);
                    SetWindowPos(hWnd,HWND_TOPMOST,r.left+dx,r.top+dy,0,0,SWP_NOSIZE|SWP_NOACTIVATE);
                }
            }
            break;
        case WM_LBUTTONUP:
            ReleaseCapture();
            showTimer.Start(SHOWTIMER_INTERVAL);
            break;
        case WM_LBUTTONDBLCLK:
            SendMessage( hMainWnd, WM_COMMAND, MENU_CONFIG, 0 );
            break;
        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// The CTimer callbacks fire on a timer-queue thread. Marshal them onto the UI
// thread so they never race with key handling or prepareLabels() (which frees
// and rebuilds the fonts and the ticker height).
static void postTickerTick() {
    if(hMainWnd) {
        PostMessage(hMainWnd, WM_APP_TICKER_TICK, 0, 0);
    }
}
static void postPreviewTick() {
    if(hMainWnd) {
        PostMessage(hMainWnd, WM_APP_PREVIEW_TICK, 0, 0);
    }
}

// Centers the settings window on the work area.
static void positionSettingsDialog() {
    if(!hDlgSettings) {
        return;
    }
    RECT rt;
    GetWindowRect(hDlgSettings, &rt);
    int w = rt.right - rt.left;
    int h = rt.bottom - rt.top;
    int x = desktopRect.left + ((desktopRect.right - desktopRect.left) - w) / 2;
    int y = desktopRect.top + ((desktopRect.bottom - desktopRect.top) - h) * 45 / 100;
    if(x < desktopRect.left) {
        x = desktopRect.left;
    }
    if(y < desktopRect.top) {
        y = desktopRect.top;
    }
    SetWindowPos(hDlgSettings, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void showSettingsDialog() {
    if(!hDlgSettings || !IsWindow(hDlgSettings)) {
        hDlgSettings = CreateDialog(hInstance, MAKEINTRESOURCE(IDD_DLGSETTINGS),
                NULL, (DLGPROC)SettingsWndProc);
    }
    if(!hDlgSettings) {
        return;
    }
    if(IsWindowVisible(hDlgSettings)) {
        SetForegroundWindow(hDlgSettings);
        return;
    }
    CopyMemory(&previewLabelSettings, &labelSettings, sizeof(previewLabelSettings));
    renderSettingsData(hDlgSettings);
    positionSettingsDialog();
    ShowWindow(hDlgSettings, SW_SHOW);
    SetForegroundWindow(hDlgSettings);
    previewTimer.Start(PREVIEWTIMER_INTERVAL);
}

// --- statistics window ----------------------------------------------------
static StatsSnapshot gStatsSnap;
static BOOL gStatsSnapValid = FALSE;
static int gStatsChartMode = 0; // 0 = hourly bars, 1 = daily trend line

static void statsRangeLabelLocalized(int range, LPWSTR buf, int cch) {
    statsRangeLabel(range, buf, cch);
    if(!buf[0]) {
        wcsncpy_s(buf, cch, T(L"暂无数据"), _TRUNCATE);
    }
}

struct HeatKey {
    UINT vk;
    const WCHAR *label;
    float x, y, w, h;
};

static const HeatKey gHeatKeys[] = {
    // function row
    {VK_ESCAPE, L"Esc", 0, 0, 1, 1},
    {VK_F1, L"F1", 2, 0, 1, 1}, {VK_F2, L"F2", 3, 0, 1, 1},
    {VK_F3, L"F3", 4, 0, 1, 1}, {VK_F4, L"F4", 5, 0, 1, 1},
    {VK_F5, L"F5", 6.5f, 0, 1, 1}, {VK_F6, L"F6", 7.5f, 0, 1, 1},
    {VK_F7, L"F7", 8.5f, 0, 1, 1}, {VK_F8, L"F8", 9.5f, 0, 1, 1},
    {VK_F9, L"F9", 11, 0, 1, 1}, {VK_F10, L"F10", 12, 0, 1, 1},
    {VK_F11, L"F11", 13, 0, 1, 1}, {VK_F12, L"F12", 14, 0, 1, 1},
    {VK_SNAPSHOT, L"Prt", 15.5f, 0, 1, 1},
    {VK_SCROLL, L"Scr", 16.5f, 0, 1, 1},
    {VK_PAUSE, L"Pse", 17.5f, 0, 1, 1},
    {VK_NUMLOCK, L"Num", 19, 0, 1, 1},
    {VK_DIVIDE, L"/", 20, 0, 1, 1},
    {VK_MULTIPLY, L"*", 21, 0, 1, 1},
    {VK_SUBTRACT, L"-", 22, 0, 1, 1},

    // number row
    {VK_OEM_3, L"`", 0, 1, 1, 1},
    {'1', L"1", 1, 1, 1, 1}, {'2', L"2", 2, 1, 1, 1},
    {'3', L"3", 3, 1, 1, 1}, {'4', L"4", 4, 1, 1, 1},
    {'5', L"5", 5, 1, 1, 1}, {'6', L"6", 6, 1, 1, 1},
    {'7', L"7", 7, 1, 1, 1}, {'8', L"8", 8, 1, 1, 1},
    {'9', L"9", 9, 1, 1, 1}, {'0', L"0", 10, 1, 1, 1},
    {VK_OEM_MINUS, L"-", 11, 1, 1, 1},
    {VK_OEM_PLUS, L"=", 12, 1, 1, 1},
    {VK_BACK, L"Bksp", 13, 1, 2, 1},
    {VK_INSERT, L"Ins", 15.5f, 1, 1, 1},
    {VK_HOME, L"Hm", 16.5f, 1, 1, 1},
    {VK_PRIOR, L"PU", 17.5f, 1, 1, 1},
    {VK_NUMPAD7, L"7", 19, 1, 1, 1},
    {VK_NUMPAD8, L"8", 20, 1, 1, 1},
    {VK_NUMPAD9, L"9", 21, 1, 1, 1},
    {VK_ADD, L"+", 22, 1, 1, 2},

    // top letter row
    {VK_TAB, L"Tab", 0, 2, 1.5f, 1},
    {'Q', L"Q", 1.5f, 2, 1, 1}, {'W', L"W", 2.5f, 2, 1, 1},
    {'E', L"E", 3.5f, 2, 1, 1}, {'R', L"R", 4.5f, 2, 1, 1},
    {'T', L"T", 5.5f, 2, 1, 1}, {'Y', L"Y", 6.5f, 2, 1, 1},
    {'U', L"U", 7.5f, 2, 1, 1}, {'I', L"I", 8.5f, 2, 1, 1},
    {'O', L"O", 9.5f, 2, 1, 1}, {'P', L"P", 10.5f, 2, 1, 1},
    {VK_OEM_4, L"[", 11.5f, 2, 1, 1},
    {VK_OEM_6, L"]", 12.5f, 2, 1, 1},
    {VK_OEM_5, L"\\", 13.5f, 2, 1.5f, 1},
    {VK_DELETE, L"Del", 15.5f, 2, 1, 1},
    {VK_END, L"End", 16.5f, 2, 1, 1},
    {VK_NEXT, L"PD", 17.5f, 2, 1, 1},
    {VK_NUMPAD4, L"4", 19, 2, 1, 1},
    {VK_NUMPAD5, L"5", 20, 2, 1, 1},
    {VK_NUMPAD6, L"6", 21, 2, 1, 1},

    // home row
    {VK_CAPITAL, L"Caps", 0, 3, 1.75f, 1},
    {'A', L"A", 1.75f, 3, 1, 1}, {'S', L"S", 2.75f, 3, 1, 1},
    {'D', L"D", 3.75f, 3, 1, 1}, {'F', L"F", 4.75f, 3, 1, 1},
    {'G', L"G", 5.75f, 3, 1, 1}, {'H', L"H", 6.75f, 3, 1, 1},
    {'J', L"J", 7.75f, 3, 1, 1}, {'K', L"K", 8.75f, 3, 1, 1},
    {'L', L"L", 9.75f, 3, 1, 1},
    {VK_OEM_1, L";", 10.75f, 3, 1, 1},
    {VK_OEM_7, L"'", 11.75f, 3, 1, 1},
    {VK_RETURN, L"Enter", 12.75f, 3, 2.25f, 1},
    {VK_NUMPAD1, L"1", 19, 3, 1, 1},
    {VK_NUMPAD2, L"2", 20, 3, 1, 1},
    {VK_NUMPAD3, L"3", 21, 3, 1, 1},
    {VK_RETURN, L"Ent", 22, 3, 1, 2},

    // bottom letter row
    {VK_LSHIFT, L"Shift", 0, 4, 2.25f, 1},
    {'Z', L"Z", 2.25f, 4, 1, 1}, {'X', L"X", 3.25f, 4, 1, 1},
    {'C', L"C", 4.25f, 4, 1, 1}, {'V', L"V", 5.25f, 4, 1, 1},
    {'B', L"B", 6.25f, 4, 1, 1}, {'N', L"N", 7.25f, 4, 1, 1},
    {'M', L"M", 8.25f, 4, 1, 1},
    {VK_OEM_COMMA, L",", 9.25f, 4, 1, 1},
    {VK_OEM_PERIOD, L".", 10.25f, 4, 1, 1},
    {VK_OEM_2, L"/", 11.25f, 4, 1, 1},
    {VK_RSHIFT, L"Shift", 12.25f, 4, 2.75f, 1},
    {VK_UP, L"↑", 16.5f, 4, 1, 1},
    {VK_NUMPAD0, L"0", 19, 4, 2, 1},
    {VK_DECIMAL, L".", 21, 4, 1, 1},

    // space row
    {VK_LCONTROL, L"Ctrl", 0, 5, 1.25f, 1},
    {VK_LWIN, L"Win", 1.25f, 5, 1.25f, 1},
    {VK_LMENU, L"Alt", 2.5f, 5, 1.25f, 1},
    {VK_SPACE, L"Space", 3.75f, 5, 6.25f, 1},
    {VK_RMENU, L"Alt", 10, 5, 1.25f, 1},
    {VK_RWIN, L"Win", 11.25f, 5, 1.25f, 1},
    {VK_APPS, L"Menu", 12.5f, 5, 1.25f, 1},
    {VK_RCONTROL, L"Ctrl", 13.75f, 5, 1.25f, 1},
    {VK_LEFT, L"←", 15.5f, 5, 1, 1},
    {VK_DOWN, L"↓", 16.5f, 5, 1, 1},
    {VK_RIGHT, L"→", 17.5f, 5, 1, 1}
};

static DWORD heatCount(const StatsSnapshot &s, UINT vk) {
    DWORD count = s.keyCounts[vk & 0xFF];
    if(vk == VK_LSHIFT) {
        count += s.keyCounts[VK_SHIFT];
    } else if(vk == VK_LCONTROL) {
        count += s.keyCounts[VK_CONTROL];
    } else if(vk == VK_LMENU) {
        count += s.keyCounts[VK_MENU];
    }
    return count;
}

static void formatDuration(DWORD ms, LPWSTR buf, int cch) {
    DWORD sec = ms / 1000;
    if(sec >= 3600) {
        swprintf_s(buf, cch, L"%uh %um", sec / 3600, (sec % 3600) / 60);
    } else if(sec >= 60) {
        swprintf_s(buf, cch, L"%um %us", sec / 60, sec % 60);
    } else {
        swprintf_s(buf, cch, L"%us", sec);
    }
}

static double statsWpm(DWORD keys, DWORD activeMs) {
    if(activeMs < 1000 || keys == 0) {
        return 0.0;
    }
    return (keys / 5.0) / (activeMs / 60000.0);
}

// --- stats list sorting ----------------------------------------------------
struct StatsKeyRow {
    std::wstring name;
    DWORD count;
};

struct StatsAppRow {
    std::wstring name;
    DWORD keys;
    DWORD mouse;
    DWORD wheel;
    DWORD activeMs;
};

// Last header click per list. Column 0 is the name column; the remaining
// columns are numeric. Direction 0 = descending, 1 = ascending.
static int gKeySortCol = 1;
static int gKeySortAsc = 0;
static int gAppSortCol = 1;
static int gAppSortAsc = 0;
static BOOL gStatsForceRebuild = FALSE;

static bool keyRowLess(const StatsKeyRow &a, const StatsKeyRow &b) {
    if(gKeySortCol == 0) {
        int r = lstrcmpiW(a.name.c_str(), b.name.c_str());
        if(r != 0) {
            return gKeySortAsc ? r < 0 : r > 0;
        }
    } else if(a.count != b.count) {
        return gKeySortAsc ? a.count < b.count : a.count > b.count;
    }
    return a.name < b.name;
}

static bool appRowLess(const StatsAppRow &a, const StatsAppRow &b) {
    switch(gAppSortCol) {
        case 0: {
            int r = lstrcmpiW(a.name.c_str(), b.name.c_str());
            if(r != 0) {
                return gAppSortAsc ? r < 0 : r > 0;
            }
            break;
        }
        case 1:
            if(a.keys != b.keys) {
                return gAppSortAsc ? a.keys < b.keys : a.keys > b.keys;
            }
            break;
        case 2:
            if(a.mouse != b.mouse) {
                return gAppSortAsc ? a.mouse < b.mouse : a.mouse > b.mouse;
            }
            break;
        case 3:
            if(a.wheel != b.wheel) {
                return gAppSortAsc ? a.wheel < b.wheel : a.wheel > b.wheel;
            }
            break;
        case 4:
            if(a.activeMs != b.activeMs) {
                return gAppSortAsc ? a.activeMs < b.activeMs : a.activeMs > b.activeMs;
            }
            break;
    }
    return a.name < b.name;
}

static std::vector<StatsKeyRow> buildKeyRows(BOOL comboMode) {
    std::vector<StatsKeyRow> rows;
    if(comboMode) {
        for(int i = 0; i < gStatsSnap.comboCount; i++) {
            StatsKeyRow row;
            row.name = gStatsSnap.combos[i].combo;
            row.count = gStatsSnap.combos[i].count;
            rows.push_back(row);
        }
    } else {
        for(UINT vk = 0; vk < 256; vk++) {
            if(!gStatsSnap.keyCounts[vk]) {
                continue;
            }
            StatsKeyRow row;
            WCHAR name[64];
            statsKeyName(vk, name, 64);
            row.name = name;
            row.count = gStatsSnap.keyCounts[vk];
            rows.push_back(row);
        }
    }
    std::sort(rows.begin(), rows.end(), keyRowLess);
    return rows;
}

static std::vector<StatsAppRow> buildAppRows() {
    std::vector<StatsAppRow> rows;
    for(int i = 0; i < gStatsSnap.appCount; i++) {
        StatsAppRow row;
        row.name = gStatsSnap.apps[i].name;
        row.keys = gStatsSnap.apps[i].keys;
        row.mouse = gStatsSnap.apps[i].mouse;
        row.wheel = gStatsSnap.apps[i].wheel;
        row.activeMs = gStatsSnap.apps[i].activeMs;
        rows.push_back(row);
    }
    std::sort(rows.begin(), rows.end(), appRowLess);
    return rows;
}

// Draws the up/down arrow on the header of the sorted column.
static void setSortArrow(HWND hList, int col, BOOL asc) {
    HWND hHeader = ListView_GetHeader(hList);
    if(!hHeader) {
        return;
    }
    int count = Header_GetItemCount(hHeader);
    for(int i = 0; i < count; i++) {
        HDITEM hdi;
        ZeroMemory(&hdi, sizeof(hdi));
        hdi.mask = HDI_FORMAT;
        if(Header_GetItem(hHeader, i, &hdi)) {
            hdi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if(i == col) {
                hdi.fmt |= asc ? HDF_SORTUP : HDF_SORTDOWN;
            }
            Header_SetItem(hHeader, i, &hdi);
        }
    }
}

// --- stats list views ------------------------------------------------------
static void setKeyListHeader(BOOL comboMode) {
    HWND h = GetDlgItem(hDlgStats, IDC_STATS_TOPKEYS);
    if(!h) {
        return;
    }
    LVCOLUMN col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT;
    col.pszText = comboMode ? (LPWSTR)T(L"快捷键") : (LPWSTR)T(L"按键");
    ListView_SetColumn(h, 0, &col);
}

static void insertStatsItem(HWND h, int item, LPCWSTR text) {
    LVITEM lvi;
    ZeroMemory(&lvi, sizeof(lvi));
    lvi.mask = LVIF_TEXT;
    lvi.iItem = item;
    lvi.pszText = (LPWSTR)text;
    ListView_InsertItem(h, &lvi);
}

// --- app icons ------------------------------------------------------------
static HIMAGELIST gAppIconList = NULL;
static int gAppGenericIcon = -1;
static std::map<std::wstring, int> gAppIconCache;   // exe path -> image index
static std::map<std::wstring, std::wstring> gAppPathMap; // base name -> path
static std::map<std::wstring, std::wstring> gAppRegPath; // base name -> App Paths value
static DWORD gAppPathTick = 0;

static int genericAppIcon() {
    if(gAppGenericIcon >= 0 || !gAppIconList) {
        return gAppGenericIcon;
    }
    SHFILEINFOW sfi;
    ZeroMemory(&sfi, sizeof(sfi));
    if(SHGetFileInfoW(L"file.exe", FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
            SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES)
            && sfi.hIcon) {
        gAppGenericIcon = ImageList_AddIcon(gAppIconList, sfi.hIcon);
        DestroyIcon(sfi.hIcon);
    }
    return gAppGenericIcon;
}

static int appIconIndex(LPCWSTR path) {
    if(!gAppIconList) {
        return -1;
    }
    if(!path || !path[0]) {
        return genericAppIcon();
    }
    std::map<std::wstring, int>::iterator it = gAppIconCache.find(path);
    if(it != gAppIconCache.end()) {
        return it->second;
    }
    SHFILEINFOW sfi;
    ZeroMemory(&sfi, sizeof(sfi));
    int index = -1;
    if(SHGetFileInfoW(path, 0, &sfi, sizeof(sfi),
            SHGFI_ICON | SHGFI_SMALLICON) && sfi.hIcon) {
        index = ImageList_AddIcon(gAppIconList, sfi.hIcon);
        DestroyIcon(sfi.hIcon);
    }
    if(index < 0) {
        index = genericAppIcon();
    } else {
        gAppIconCache[path] = index;
    }
    return index;
}

// Maps running processes' base names to their exe paths so the app list can
// show real icons without storing paths in the statistics file. Apps that are
// not running fall back to the generic executable icon.
static void refreshAppPathMap() {
    gAppPathMap.clear();
    DWORD pids[1024];
    DWORD needed = 0;
    if(EnumProcesses(pids, sizeof(pids), &needed)) {
        int count = (int)(needed / sizeof(DWORD));
        if(count > (int)(sizeof(pids) / sizeof(pids[0]))) {
            count = (int)(sizeof(pids) / sizeof(pids[0]));
        }
        for(int i = 0; i < count; i++) {
            if(pids[i] == 0) {
                continue;
            }
            HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                    FALSE, pids[i]);
            if(!p) {
                continue;
            }
            WCHAR path[MAX_PATH];
            if(GetModuleFileNameExW(p, NULL, path, MAX_PATH) > 0) {
                const WCHAR* base = wcsrchr(path, L'\\');
                base = base ? base + 1 : path;
                std::wstring key(base);
                if(gAppPathMap.find(key) == gAppPathMap.end()) {
                    gAppPathMap[key] = path;
                }
            }
            CloseHandle(p);
        }
    }
    gAppPathTick = GetTickCount();
}

// Fallback for apps that are not running: Windows keeps an App Paths entry for
// many installed programs, which gives us a current exe path (and its icon)
// without persisting any path in the statistics file.
static void appPathFromRegistry(LPCWSTR name, std::wstring &out) {
    out.clear();
    std::map<std::wstring, std::wstring>::iterator it = gAppRegPath.find(name);
    if(it != gAppRegPath.end()) {
        out = it->second;
        return;
    }
    WCHAR sub[512];
    swprintf_s(sub, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%s", name);
    WCHAR value[MAX_PATH] = L"";
    HKEY roots[2] = {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER};
    for(int r = 0; r < 2 && !value[0]; r++) {
        HKEY hk;
        if(RegOpenKeyExW(roots[r], sub, 0, KEY_QUERY_VALUE, &hk) != ERROR_SUCCESS) {
            continue;
        }
        DWORD cb = sizeof(value);
        DWORD type = 0;
        if(RegQueryValueExW(hk, NULL, NULL, &type, (LPBYTE)value, &cb) == ERROR_SUCCESS
                && type == REG_SZ) {
            value[MAX_PATH - 1] = L'\0';
            WCHAR* v = value;
            while(*v == L' ' || *v == L'"') {
                v++;
            }
            size_t len = wcslen(v);
            while(len > 0 && (v[len - 1] == L' ' || v[len - 1] == L'"')) {
                v[--len] = L'\0';
            }
            if(len > 0) {
                memmove(value, v, (len + 1) * sizeof(WCHAR));
            } else {
                value[0] = L'\0';
            }
        }
        RegCloseKey(hk);
    }
    gAppRegPath[std::wstring(name)] = value;
    out = value;
}

static void insertAppItem(HWND h, int item, LPCWSTR name, LPCWSTR path) {
    LVITEM lvi;
    ZeroMemory(&lvi, sizeof(lvi));
    lvi.mask = LVIF_TEXT;
    lvi.iItem = item;
    lvi.pszText = (LPWSTR)name;
    int icon = appIconIndex(path);
    if(icon >= 0) {
        lvi.mask |= LVIF_IMAGE;
        lvi.iImage = icon;
    }
    ListView_InsertItem(h, &lvi);
}

static void setStatsSubItem(HWND h, int item, int sub, unsigned value) {
    WCHAR buf[32];
    swprintf_s(buf, L"%u", value);
    ListView_SetItemText(h, item, sub, buf);
}

static void setupStatsLists(HWND hwndDlg) {
    HWND hKeys = GetDlgItem(hwndDlg, IDC_STATS_TOPKEYS);
    HWND hApps = GetDlgItem(hwndDlg, IDC_STATS_APPS);
    if(!hKeys || !hApps) {
        return;
    }
    HFONT font = (HFONT)SendMessage(hwndDlg, WM_GETFONT, 0, 0);
    if(font) {
        SendMessage(hKeys, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessage(hApps, WM_SETFONT, (WPARAM)font, TRUE);
    }
    ListView_SetExtendedListViewStyle(hKeys,
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetExtendedListViewStyle(hApps,
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    if(!gAppIconList) {
        int cx = GetSystemMetrics(SM_CXSMICON);
        int cy = GetSystemMetrics(SM_CYSMICON);
        if(cx <= 0) {
            cx = 16;
        }
        if(cy <= 0) {
            cy = 16;
        }
        gAppIconList = ImageList_Create(cx, cy, ILC_COLOR32 | ILC_MASK, 0, 16);
        if(gAppIconList) {
            ListView_SetImageList(hApps, gAppIconList, LVSIL_SMALL);
        }
    }

    RECT rc;
    ZeroMemory(&rc, sizeof(rc));
    int usable = 220;
    if(GetClientRect(hKeys, &rc)) {
        usable = rc.right - rc.left - GetSystemMetrics(SM_CXVSCROLL);
    }
    if(usable < 80) {
        usable = 80;
    }

    LVCOLUMN col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    int keyName = usable * 72 / 100;
    col.fmt = LVCFMT_LEFT;
    col.cx = keyName;
    col.pszText = (LPWSTR)T(L"按键");
    ListView_InsertColumn(hKeys, 0, &col);
    col.fmt = LVCFMT_RIGHT;
    col.cx = usable - keyName;
    col.pszText = (LPWSTR)T(L"次数");
    ListView_InsertColumn(hKeys, 1, &col);

    ZeroMemory(&rc, sizeof(rc));
    usable = 420;
    if(GetClientRect(hApps, &rc)) {
        usable = rc.right - rc.left - GetSystemMetrics(SM_CXVSCROLL);
    }
    if(usable < 160) {
        usable = 160;
    }
    int appName = usable * 46 / 100;
    int appKeys = usable * 12 / 100;
    int appMouse = usable * 12 / 100;
    int appWheel = usable * 11 / 100;
    int appActive = usable - appName - appKeys - appMouse - appWheel;

    static const WCHAR *appTitles[] = {
        T(L"应用"), T(L"按键"), T(L"点击"), T(L"滚轮"), T(L"活跃")
    };
    int appWidths[5] = {
        appName, appKeys, appMouse, appWheel, appActive
    };
    for(int i = 0; i < 5; i++) {
        col.fmt = (i == 0) ? LVCFMT_LEFT : LVCFMT_RIGHT;
        col.cx = appWidths[i];
        col.pszText = (LPWSTR)appTitles[i];
        ListView_InsertColumn(hApps, i, &col);
    }
}

static void refreshStatsWindow() {
    if(!hDlgStats || !IsWindowVisible(hDlgStats)) {
        return;
    }
    int range = ComboBox_GetCurSel(GetDlgItem(hDlgStats, IDC_STATS_RANGE));
    if(range < 0 || range > STATS_RANGE_ALL) {
        range = STATS_RANGE_TODAY;
    }
    statsSnapshot(range, &gStatsSnap);
    gStatsSnapValid = TRUE;

    WCHAR active[64], summary[512];
    formatDuration(gStatsSnap.activeMs, active, 64);
    swprintf_s(summary, T(L"按键 %u   鼠标 %u   滚轮 %u   活跃 %s   WPM %.1f   应用 %d%s"),
            gStatsSnap.keys, gStatsSnap.mouse, gStatsSnap.wheel, active,
            statsWpm(gStatsSnap.keys, gStatsSnap.activeMs), gStatsSnap.appCount,
            statsGetEnabled() ? L"" : T(L"   [统计已暂停]"));
    WCHAR current[512] = L"";
    if(GetDlgItemText(hDlgStats, IDC_STATS_SUMMARY, current, 512) == 0
            || wcscmp(current, summary) != 0) {
        SetDlgItemText(hDlgStats, IDC_STATS_SUMMARY, summary);
    }

    WCHAR rangeText[64], hoursLabel[160], currentHours[160] = L"";
    if(gStatsChartMode == 1) {
        statsTrendLabel(range, rangeText, 64);
        if(!rangeText[0]) {
            wcsncpy_s(rangeText, T(L"暂无数据"), _TRUNCATE);
        }
        swprintf_s(hoursLabel, T(L"每日趋势   %s"), rangeText);
    } else {
        statsRangeLabelLocalized(range, rangeText, 64);
        swprintf_s(hoursLabel, T(L"每小时按键   %s"), rangeText);
    }
    if(GetDlgItemText(hDlgStats, IDC_STATS_HOURS_LBL, currentHours, 160) == 0
            || wcscmp(currentHours, hoursLabel) != 0) {
        SetDlgItemText(hDlgStats, IDC_STATS_HOURS_LBL, hoursLabel);
    }

    // Rebuilding the lists every tick would reset their scroll position, so
    // only touch them when the numbers actually changed.
    static DWORD lastSig = 0;
    static BOOL lastSigValid = FALSE;
    BOOL showAll = (BST_CHECKED == IsDlgButtonChecked(hDlgStats, IDC_STATS_ALLKEYS));
    BOOL comboMode = (BST_CHECKED == IsDlgButtonChecked(hDlgStats, IDC_STATS_COMBO));
    DWORD sig = (DWORD)range * 7919u + gStatsSnap.keys * 31u
            + gStatsSnap.mouse * 131u + gStatsSnap.wheel * 17u
            + gStatsSnap.appCount + (showAll ? 1u : 0u) * 3u
            + (comboMode ? 1u : 0u) * 11u;
    BOOL rebuild = !lastSigValid || sig != lastSig;
    if(gStatsForceRebuild) {
        rebuild = TRUE;
        gStatsForceRebuild = FALSE;
    }
    lastSig = sig;
    lastSigValid = TRUE;

    if(rebuild) {
        HWND hKeys = GetDlgItem(hDlgStats, IDC_STATS_TOPKEYS);
        HWND hApps = GetDlgItem(hDlgStats, IDC_STATS_APPS);
        setKeyListHeader(comboMode);

        int keyTop = (int)ListView_GetTopIndex(hKeys);
        int appTop = (int)ListView_GetTopIndex(hApps);
        if(keyTop < 0) {
            keyTop = 0;
        }
        if(appTop < 0) {
            appTop = 0;
        }

        SendMessage(hKeys, WM_SETREDRAW, FALSE, 0);
        SendMessage(hApps, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(hKeys);
        ListView_DeleteAllItems(hApps);

        int limit = showAll ? 256 : 10;
        std::vector<StatsKeyRow> keyRows = buildKeyRows(comboMode);
        int item = 0;
        for(size_t i = 0; i < keyRows.size() && item < limit; i++, item++) {
            insertStatsItem(hKeys, item, keyRows[i].name.c_str());
            setStatsSubItem(hKeys, item, 1, keyRows[i].count);
        }

        if(GetTickCount() - gAppPathTick > 10000) {
            refreshAppPathMap();
        }
        std::vector<StatsAppRow> appRows = buildAppRows();
        for(size_t i = 0; i < appRows.size(); i++) {
            std::wstring path;
            std::map<std::wstring, std::wstring>::iterator pi =
                    gAppPathMap.find(appRows[i].name);
            if(pi != gAppPathMap.end()) {
                path = pi->second;
            } else {
                appPathFromRegistry(appRows[i].name.c_str(), path);
            }
            insertAppItem(hApps, (int)i, appRows[i].name.c_str(), path.c_str());
            setStatsSubItem(hApps, (int)i, 1, appRows[i].keys);
            setStatsSubItem(hApps, (int)i, 2, appRows[i].mouse);
            setStatsSubItem(hApps, (int)i, 3, appRows[i].wheel);
            WCHAR dur[32];
            formatDuration(appRows[i].activeMs, dur, 32);
            ListView_SetItemText(hApps, (int)i, 4, dur);
        }

        SendMessage(hKeys, WM_SETREDRAW, TRUE, 0);
        SendMessage(hApps, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hKeys, NULL, FALSE);
        InvalidateRect(hApps, NULL, FALSE);
        if(keyTop > 0 && keyTop < ListView_GetItemCount(hKeys)) {
            ListView_EnsureVisible(hKeys, keyTop, FALSE);
        }
        if(appTop > 0 && appTop < ListView_GetItemCount(hApps)) {
            ListView_EnsureVisible(hApps, appTop, FALSE);
        }

        // Only repaint the charts when the numbers changed; repainting them
        // every timer tick made the heatmap visibly flicker.
        InvalidateRect(GetDlgItem(hDlgStats, IDC_STATS_HOURS), NULL, FALSE);
        InvalidateRect(GetDlgItem(hDlgStats, IDC_STATS_HEATMAP), NULL, FALSE);
    }
}

static void drawStatsHours(LPDRAWITEMSTRUCT di) {
    int w = di->rcItem.right - di->rcItem.left;
    int h = di->rcItem.bottom - di->rcItem.top;
    if(w <= 0 || h <= 0) {
        return;
    }
    // Draw into an off-screen bitmap first so the control never shows a
    // half-painted frame (which looks like flicker).
    HDC memDC = CreateCompatibleDC(di->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(di->hDC, w, h);
    if(!memDC || !memBmp) {
        if(memBmp) {
            DeleteObject(memBmp);
        }
        if(memDC) {
            DeleteDC(memDC);
        }
        return;
    }
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.Clear(Color(255, 250, 250, 250));

        DWORD maxCount = 0;
        if(gStatsSnapValid) {
            for(int i = 0; i < 24; i++) {
                if(gStatsSnap.hours[i] > maxCount) {
                    maxCount = gStatsSnap.hours[i];
                }
            }
        }
        Font labelFont(L"Segoe UI", 7.5f, FontStyleRegular, UnitPixel);
        StringFormat center;
        center.SetAlignment(StringAlignmentCenter);
        SolidBrush textBrush(Color(255, 80, 80, 80));
        if(maxCount == 0) {
            g.DrawString(T(L"暂无数据"), 4, &labelFont, RectF(0, 0, (REAL)w, (REAL)h),
                    &center, &textBrush);
        } else {
            REAL left = 22, right = 8, top = 18, bottom = 18;
            REAL chartW = w - left - right;
            REAL chartH = h - top - bottom;
            REAL barW = chartW / 24.0f;
            SolidBrush barBrush(Color(255, 70, 140, 220));
            Font valueFont(L"Segoe UI", 7.5f, FontStyleRegular, UnitPixel);
            SolidBrush valueBrush(Color(255, 55, 55, 55));
            for(int i = 0; i < 24; i++) {
                DWORD count = gStatsSnap.hours[i];
                REAL bh = chartH * (REAL)count / (REAL)maxCount;
                if(count && bh < 1) {
                    bh = 1;
                }
                REAL barTop = top + chartH - bh;
                RectF bar(left + i * barW + 1, barTop, barW - 2, bh);
                if(bh > 0) {
                    g.FillRectangle(&barBrush, bar);
                }
                if(count > 0) {
                    WCHAR value[16];
                    swprintf_s(value, L"%u", count);
                    g.DrawString(value, (INT)wcslen(value), &valueFont,
                            RectF(left + i * barW, barTop - 11, barW, 11),
                            &center, &valueBrush);
                }
            }
            for(int i = 0; i < 24; i += 3) {
                WCHAR label[8];
                swprintf_s(label, L"%d时", i);
                g.DrawString(label, (INT)wcslen(label), &labelFont,
                        RectF(left + i * barW, top + chartH + 2, barW, bottom - 2),
                        &center, &textBrush);
            }
            g.DrawString(L"23时", 3, &labelFont,
                    RectF(left + 23 * barW, top + chartH + 2, barW, bottom - 2),
                    &center, &textBrush);
        }
    }
    BitBlt(di->hDC, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

// Draws the daily (or bucketed) key trend as a line with a light filled area.
static void drawStatsTrend(LPDRAWITEMSTRUCT di) {
    int w = di->rcItem.right - di->rcItem.left;
    int h = di->rcItem.bottom - di->rcItem.top;
    if(w <= 0 || h <= 0) {
        return;
    }
    HDC memDC = CreateCompatibleDC(di->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(di->hDC, w, h);
    if(!memDC || !memBmp) {
        if(memBmp) {
            DeleteObject(memBmp);
        }
        if(memDC) {
            DeleteDC(memDC);
        }
        return;
    }
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.Clear(Color(255, 250, 250, 250));

        int range = ComboBox_GetCurSel(GetDlgItem(hDlgStats, IDC_STATS_RANGE));
        if(range < 0 || range > STATS_RANGE_ALL) {
            range = STATS_RANGE_TODAY;
        }
        StatsDayPoint pts[64];
        int n = statsTrendSeries(range, pts, 64);
        DWORD maxCount = 0;
        for(int i = 0; i < n; i++) {
            if(pts[i].keys > maxCount) {
                maxCount = pts[i].keys;
            }
        }

        Font labelFont(L"Segoe UI", 7.5f, FontStyleRegular, UnitPixel);
        StringFormat center;
        center.SetAlignment(StringAlignmentCenter);
        SolidBrush textBrush(Color(255, 80, 80, 80));
        if(n == 0 || maxCount == 0) {
            g.DrawString(T(L"暂无数据"), 4, &labelFont, RectF(0, 0, (REAL)w, (REAL)h),
                    &center, &textBrush);
        } else {
            REAL left = 38, right = 10, top = 14, bottom = 18;
            REAL chartW = w - left - right;
            REAL chartH = h - top - bottom;

            Pen gridPen(Color(255, 232, 232, 232), 1.0f);
            g.DrawLine(&gridPen, left, top, left + chartW, top);
            g.DrawLine(&gridPen, left, top + chartH / 2, left + chartW, top + chartH / 2);
            g.DrawLine(&gridPen, left, top + chartH, left + chartW, top + chartH);

            StringFormat rightAlign;
            rightAlign.SetAlignment(StringAlignmentFar);
            WCHAR value[24];
            swprintf_s(value, L"%u", maxCount);
            g.DrawString(value, (INT)wcslen(value), &labelFont,
                    RectF(0, top - 6, left - 4, 12), &rightAlign, &textBrush);
            g.DrawString(L"0", 1, &labelFont,
                    RectF(0, top + chartH - 6, left - 4, 12), &rightAlign, &textBrush);

            PointF points[64];
            for(int i = 0; i < n; i++) {
                REAL x = (n == 1) ? (left + chartW / 2)
                        : (left + chartW * (REAL)i / (REAL)(n - 1));
                REAL y = top + chartH * (1.0f - (REAL)pts[i].keys / (REAL)maxCount);
                points[i] = PointF(x, y);
            }

            if(n > 1) {
                PointF area[66];
                area[0] = PointF(points[0].X, top + chartH);
                for(int i = 0; i < n; i++) {
                    area[i + 1] = points[i];
                }
                area[n + 1] = PointF(points[n - 1].X, top + chartH);
                SolidBrush fillBrush(Color(48, 70, 140, 220));
                g.FillPolygon(&fillBrush, area, n + 2);
                Pen linePen(Color(255, 70, 140, 220), 1.8f);
                g.DrawLines(&linePen, points, n);
            }
            if(n <= 40) {
                SolidBrush dotBrush(Color(255, 70, 140, 220));
                for(int i = 0; i < n; i++) {
                    g.FillEllipse(&dotBrush, points[i].X - 2.0f, points[i].Y - 2.0f, 4.0f, 4.0f);
                }
            }

            int labelIdx[3] = {0, n / 2, n - 1};
            for(int k = 0; k < 3; k++) {
                int i = labelIdx[k];
                if(k > 0 && i == labelIdx[k - 1]) {
                    continue;
                }
                WCHAR date[16];
                swprintf_s(date, L"%02d-%02d",
                        (pts[i].date / 100) % 100, pts[i].date % 100);
                REAL lx = points[i].X - 24.0f;
                if(lx < left) {
                    lx = left;
                }
                if(lx > (REAL)w - 48.0f) {
                    lx = (REAL)w - 48.0f;
                }
                g.DrawString(date, (INT)wcslen(date), &labelFont,
                        RectF(lx, top + chartH + 2, 48, bottom - 2),
                        &center, &textBrush);
            }
        }
    }
    BitBlt(di->hDC, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static void drawStatsHeatmap(LPDRAWITEMSTRUCT di) {
    int w = di->rcItem.right - di->rcItem.left;
    int h = di->rcItem.bottom - di->rcItem.top;
    if(w <= 0 || h <= 0) {
        return;
    }
    HDC memDC = CreateCompatibleDC(di->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(di->hDC, w, h);
    if(!memDC || !memBmp) {
        if(memBmp) {
            DeleteObject(memBmp);
        }
        if(memDC) {
            DeleteDC(memDC);
        }
        return;
    }
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.Clear(Color(255, 250, 250, 250));

        DWORD maxCount = 0;
        if(gStatsSnapValid) {
            for(size_t i = 0; i < _countof(gHeatKeys); i++) {
                DWORD c = heatCount(gStatsSnap, gHeatKeys[i].vk);
                if(c > maxCount) {
                    maxCount = c;
                }
            }
        }
        REAL unit = (w - 20) / 23.0f;
        REAL byHeight = (h - 20) / 6.0f;
        if(byHeight < unit) {
            unit = byHeight;
        }
        if(unit < 8) {
            unit = 8;
        }
        REAL ox = (w - 23 * unit) / 2;
        REAL oy = (h - 6 * unit) / 2;
        REAL labelSize = unit * 0.30f;
        if(labelSize < 5.5f) {
            labelSize = 5.5f;
        }
        Font labelFont(L"Segoe UI", labelSize, FontStyleRegular, UnitPixel);
        StringFormat center;
        center.SetAlignment(StringAlignmentCenter);
        center.SetLineAlignment(StringAlignmentCenter);
        SolidBrush textBrush(Color(255, 255, 255, 255));
        Pen borderPen(Color(255, 185, 185, 185), 1.0f);

        if(gStatsSnapValid) {
            for(size_t i = 0; i < _countof(gHeatKeys); i++) {
                const HeatKey &k = gHeatKeys[i];
                DWORD count = heatCount(gStatsSnap, k.vk);
                REAL t = maxCount ? (REAL)count / (REAL)maxCount : 0;
                int rr = 70 + (int)((230 - 70) * t);
                int gg = 80 + (int)((90 - 80) * t);
                int bb = 95 + (int)((60 - 95) * t);
                RectF r(ox + k.x * unit + 1, oy + k.y * unit + 1,
                        k.w * unit - 2, k.h * unit - 2);
                if(r.Width < 2 || r.Height < 2) {
                    continue;
                }
                SolidBrush fill(Color(255, (BYTE)rr, (BYTE)gg, (BYTE)bb));
                GraphicsPath path;
                REAL radius = unit * 0.16f;
                REAL dd = radius * 2;
                path.AddArc(r.X, r.Y, dd, dd, 180, 90);
                path.AddArc(r.X + r.Width - dd, r.Y, dd, dd, 270, 90);
                path.AddArc(r.X + r.Width - dd, r.Y + r.Height - dd, dd, dd, 0, 90);
                path.AddArc(r.X, r.Y + r.Height - dd, dd, dd, 90, 90);
                path.CloseFigure();
                g.FillPath(&fill, &path);
                g.DrawPath(&borderPen, &path);
                if(t < 0.25f) {
                    textBrush.SetColor(Color(255, 220, 220, 220));
                } else {
                    textBrush.SetColor(Color(255, 255, 255, 255));
                }
                g.DrawString(k.label, (INT)wcslen(k.label), &labelFont, r, &center, &textBrush);
            }
        }
    }
    BitBlt(di->hDC, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static void positionStatsDialog() {
    if(!hDlgStats) {
        return;
    }
    RECT rt;
    GetWindowRect(hDlgStats, &rt);
    int w = rt.right - rt.left;
    int h = rt.bottom - rt.top;
    int x = desktopRect.left + ((desktopRect.right - desktopRect.left) - w) / 2;
    int y = desktopRect.top + ((desktopRect.bottom - desktopRect.top) - h) * 40 / 100;
    if(x < desktopRect.left) {
        x = desktopRect.left;
    }
    if(y < desktopRect.top) {
        y = desktopRect.top;
    }
    SetWindowPos(hDlgStats, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void showStatsDialog() {
    if(!hDlgStats) {
        return;
    }
    if(IsWindowVisible(hDlgStats)) {
        SetForegroundWindow(hDlgStats);
        return;
    }
    positionStatsDialog();
    ShowWindow(hDlgStats, SW_SHOW);
    SetForegroundWindow(hDlgStats);
    refreshAppPathMap();
    refreshStatsWindow();
    // Repaint the charts on every open; when nothing changed the refresh above
    // deliberately skips it, but a freshly shown window needs one draw.
    InvalidateRect(GetDlgItem(hDlgStats, IDC_STATS_HOURS), NULL, FALSE);
    InvalidateRect(GetDlgItem(hDlgStats, IDC_STATS_HEATMAP), NULL, FALSE);
}

static void exportStatsCsv(HWND hwndDlg) {
    const WCHAR *rangeNames[STATS_RANGE_ALL + 1] = {
        T(L"今日"), T(L"本周"), T(L"本月"), T(L"全部")
    };
    static const WCHAR *rangeKeys[STATS_RANGE_ALL + 1] = {
        L"today", L"week", L"month", L"all"
    };

    int range = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_STATS_RANGE));
    if(range < 0 || range > STATS_RANGE_ALL) {
        range = STATS_RANGE_ALL;
    }
    // The checkbox exports the full history regardless of the selected range.
    if(IsDlgButtonChecked(hwndDlg, IDC_STATS_EXPORT_ALL) == BST_CHECKED) {
        range = STATS_RANGE_ALL;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    WCHAR file[MAX_PATH];
    swprintf_s(file, L"typelens_stats-%s-%04d-%02d-%02d.csv",
            rangeKeys[range], st.wYear, st.wMonth, st.wDay);

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwndDlg;
    ofn.lpstrFilter = langIsEnglish()
            ? L"CSV files (*.csv)\0*.csv\0All files\0*.*\0"
            : L"CSV 文件 (*.csv)\0*.csv\0所有文件\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"csv";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if(GetSaveFileNameW(&ofn)) {
        if(statsExportCsv(file, range)) {
            WCHAR msg[256];
            swprintf_s(msg, T(L"已导出「%s」数据，共 4 个文件："
                    L"daily / keys / combos / apps。"), rangeNames[range]);
            MessageBox(hwndDlg, msg, T(L"TypeLens 统计"),
                    MB_OK | MB_ICONINFORMATION);
        } else {
            MessageBox(hwndDlg, T(L"导出失败，请检查目标目录是否可写。"), T(L"TypeLens 统计"),
                    MB_OK | MB_ICONWARNING);
        }
    }
}

// Puts a NUL-terminated string on the clipboard as Unicode text.
static BOOL setClipboardText(HWND owner, LPCWSTR text) {
    if(!OpenClipboard(owner)) {
        return FALSE;
    }
    BOOL ok = FALSE;
    if(EmptyClipboard()) {
        size_t len = wcslen(text);
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(WCHAR));
        if(h) {
            LPWSTR p = (LPWSTR)GlobalLock(h);
            if(p) {
                memcpy(p, text, (len + 1) * sizeof(WCHAR));
                GlobalUnlock(h);
                if(SetClipboardData(CF_UNICODETEXT, h)) {
                    ok = TRUE;
                } else {
                    GlobalFree(h);
                }
            } else {
                GlobalFree(h);
            }
        }
    }
    CloseClipboard();
    return ok;
}

// Builds a readable summary of the current range and copies it to the
// clipboard, so the numbers can be pasted into a chat or a document.
static BOOL copyStatsToClipboard(HWND hwndDlg) {
    refreshStatsWindow();
    int range = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_STATS_RANGE));
    if(range < 0 || range > STATS_RANGE_ALL) {
        range = STATS_RANGE_TODAY;
    }
    WCHAR rangeText[64];
    statsRangeLabelLocalized(range, rangeText, 64);
    BOOL showAll = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_STATS_ALLKEYS));
    BOOL comboMode = (BST_CHECKED == IsDlgButtonChecked(hwndDlg, IDC_STATS_COMBO));

    WCHAR active[64];
    formatDuration(gStatsSnap.activeMs, active, 64);
    std::wstring text;
    WCHAR line[512];
    swprintf_s(line, T(L"TypeLens 统计（%s）\n"), rangeText);
    text += line;
    swprintf_s(line, T(L"按键 %u   鼠标 %u   滚轮 %u   活跃 %s   WPM %.1f   应用 %d\n\n"),
            gStatsSnap.keys, gStatsSnap.mouse, gStatsSnap.wheel, active,
            statsWpm(gStatsSnap.keys, gStatsSnap.activeMs), gStatsSnap.appCount);
    text += line;

    int limit = showAll ? 256 : 10;
    std::vector<StatsKeyRow> keyRows = buildKeyRows(comboMode);
    text += comboMode ? T(L"快捷键\n") : T(L"按键次数\n");
    int shown = 0;
    for(size_t i = 0; i < keyRows.size() && shown < limit; i++, shown++) {
        swprintf_s(line, T(L"  %s  %u\n"), keyRows[i].name.c_str(), keyRows[i].count);
        text += line;
    }
    if(keyRows.empty()) {
        text += T(L"  （无）\n");
    }

    text += T(L"\n应用统计\n");
    std::vector<StatsAppRow> appRows = buildAppRows();
    if(appRows.empty()) {
        text += T(L"  （无）\n");
    }
    for(size_t i = 0; i < appRows.size(); i++) {
        WCHAR dur[32];
        formatDuration(appRows[i].activeMs, dur, 32);
        swprintf_s(line, T(L"  %s  按键 %u  点击 %u  滚轮 %u  活跃 %s\n"),
                appRows[i].name.c_str(), appRows[i].keys, appRows[i].mouse,
                appRows[i].wheel, dur);
        text += line;
    }

    return setClipboardText(hwndDlg, text.c_str());
}

static BOOL CALLBACK StatsWndProc(HWND hwndDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg) {
        case WM_INITDIALOG:
            {
                hDlgStats = hwndDlg;
                setDialogIcon(hwndDlg);
                HWND hRange = GetDlgItem(hwndDlg, IDC_STATS_RANGE);
                ComboBox_AddString(hRange, T(L"今日"));
                ComboBox_AddString(hRange, T(L"本周"));
                ComboBox_AddString(hRange, T(L"本月"));
                ComboBox_AddString(hRange, T(L"全部"));
                ComboBox_SetCurSel(hRange, 0);
                HWND hChart = GetDlgItem(hwndDlg, IDC_STATS_CHARTMODE);
                ComboBox_AddString(hChart, T(L"每小时"));
                ComboBox_AddString(hChart, T(L"每日趋势"));
                int chartMode = GetPrivateProfileInt(L"KeyCastOW", L"statsChartMode", 0, iniFile);
                if(chartMode != 1) {
                    chartMode = 0;
                }
                gStatsChartMode = chartMode;
                ComboBox_SetCurSel(hChart, chartMode);
                setupStatsLists(hwndDlg);
                setSortArrow(GetDlgItem(hwndDlg, IDC_STATS_TOPKEYS), gKeySortCol, gKeySortAsc);
                setSortArrow(GetDlgItem(hwndDlg, IDC_STATS_APPS), gAppSortCol, gAppSortAsc);
                CheckDlgButton(hwndDlg, IDC_STATS_ALLKEYS,
                        GetPrivateProfileInt(L"KeyCastOW", L"statsShowAllKeys", 0, iniFile)
                                ? BST_CHECKED : BST_UNCHECKED);
                CheckDlgButton(hwndDlg, IDC_STATS_COMBO,
                        GetPrivateProfileInt(L"KeyCastOW", L"statsComboMode", 0, iniFile)
                                ? BST_CHECKED : BST_UNCHECKED);
                SetTimer(hwndDlg, 1, 1000, NULL);
                refreshStatsWindow();
            }
            return TRUE;
        case WM_COMMAND:
            switch(LOWORD(wParam)) {
                case IDC_STATS_RANGE:
                    if(HIWORD(wParam) == CBN_SELCHANGE) {
                        refreshStatsWindow();
                    }
                    return TRUE;
                case IDC_STATS_CHARTMODE:
                    if(HIWORD(wParam) == CBN_SELCHANGE) {
                        int mode = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_STATS_CHARTMODE));
                        gStatsChartMode = (mode == 1) ? 1 : 0;
                        writeSettingInt(L"statsChartMode", gStatsChartMode);
                        refreshStatsWindow();
                        InvalidateRect(GetDlgItem(hwndDlg, IDC_STATS_HOURS), NULL, FALSE);
                    }
                    return TRUE;
                case IDC_STATS_ALLKEYS:
                    if(HIWORD(wParam) == BN_CLICKED) {
                        writeSettingInt(L"statsShowAllKeys",
                                IsDlgButtonChecked(hwndDlg, IDC_STATS_ALLKEYS) == BST_CHECKED);
                        refreshStatsWindow();
                    }
                    return TRUE;
                case IDC_STATS_COMBO:
                    if(HIWORD(wParam) == BN_CLICKED) {
                        writeSettingInt(L"statsComboMode",
                                IsDlgButtonChecked(hwndDlg, IDC_STATS_COMBO) == BST_CHECKED);
                        refreshStatsWindow();
                    }
                    return TRUE;
                case IDC_STATS_EXPORT:
                    exportStatsCsv(hwndDlg);
                    return TRUE;
                case IDC_STATS_COPY:
                    if(copyStatsToClipboard(hwndDlg)) {
                        MessageBox(hwndDlg, T(L"已复制当前范围的统计到剪贴板。"),
                                L"TypeLens 统计", MB_OK | MB_ICONINFORMATION);
                    } else {
                        MessageBox(hwndDlg, T(L"复制失败，剪贴板可能被其他程序占用。"),
                                L"TypeLens 统计", MB_OK | MB_ICONWARNING);
                    }
                    return TRUE;
                case IDC_STATS_RESET:
                    {
                        int range = ComboBox_GetCurSel(GetDlgItem(hwndDlg, IDC_STATS_RANGE));
                        if(range < 0 || range > STATS_RANGE_ALL) {
                            range = STATS_RANGE_TODAY;
                        }
                        WCHAR rangeText[64], content[512];
                        statsRangeLabelLocalized(range, rangeText, 64);
                        swprintf_s(content,
                                T(L"当前范围：%s\n「清除 N 个月前」会保留最近 N 个月，删除更早的记录。\n此操作不可恢复。"),
                                rangeText);
                        TASKDIALOG_BUTTON buttons[6] = {
                            {101, T(L"清空当前范围")},
                            {102, T(L"清除 3 个月前")},
                            {103, T(L"清除 6 个月前")},
                            {104, T(L"清除 1 年前")},
                            {105, T(L"清空全部数据")},
                            {IDCANCEL, T(L"取消")}
                        };
                        TASKDIALOGCONFIG cfg;
                        ZeroMemory(&cfg, sizeof(cfg));
                        cfg.cbSize = sizeof(cfg);
                        cfg.hwndParent = hwndDlg;
                        cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
                        cfg.pszWindowTitle = T(L"TypeLens 统计");
                        cfg.pszMainIcon = TD_WARNING_ICON;
                        cfg.pszMainInstruction = T(L"要清空哪些统计数据？");
                        cfg.pszContent = content;
                        cfg.pButtons = buttons;
                        cfg.cButtons = 6;
                        cfg.nDefaultButton = IDCANCEL;
                        int choice = IDCANCEL;
                        TaskDialogIndirect(&cfg, &choice, NULL, NULL);
                        if(choice == 101) {
                            statsClearRange(range);
                            refreshStatsWindow();
                        } else if(choice == 102) {
                            statsClearBefore(statsMonthsAgoDate(3));
                            refreshStatsWindow();
                        } else if(choice == 103) {
                            statsClearBefore(statsMonthsAgoDate(6));
                            refreshStatsWindow();
                        } else if(choice == 104) {
                            statsClearBefore(statsMonthsAgoDate(12));
                            refreshStatsWindow();
                        } else if(choice == 105) {
                            statsClear();
                            refreshStatsWindow();
                        }
                    }
                    return TRUE;
                case IDCANCEL:
                    ShowWindow(hwndDlg, SW_HIDE);
                    return TRUE;
            }
            break;
        case WM_TIMER:
            if(wParam == 1 && IsWindowVisible(hwndDlg)) {
                refreshStatsWindow();
            }
            return TRUE;
        case WM_NOTIFY:
            {
                LPNMHDR hdr = (LPNMHDR)lParam;
                if(hdr && hdr->code == LVN_COLUMNCLICK) {
                    // The list view delivers an NMLISTVIEW here: iItem is -1
                    // for a header click and iSubItem is the clicked column.
                    struct ColumnClickInfo {
                        NMHDR hdr;
                        int iItem;
                        int iSubItem;
                    };
                    ColumnClickInfo *info = (ColumnClickInfo *)lParam;
                    int column = info->iSubItem;
                    if(column < 0) {
                        return TRUE;
                    }
                    if(hdr->idFrom == IDC_STATS_TOPKEYS) {
                        if(gKeySortCol == column) {
                            gKeySortAsc = !gKeySortAsc;
                        } else {
                            gKeySortCol = column;
                            // Start name columns A-Z, numeric columns high-to-low.
                            gKeySortAsc = (column == 0) ? 1 : 0;
                        }
                        gStatsForceRebuild = TRUE;
                        refreshStatsWindow();
                        setSortArrow(GetDlgItem(hwndDlg, IDC_STATS_TOPKEYS),
                                gKeySortCol, gKeySortAsc);
                    } else if(hdr->idFrom == IDC_STATS_APPS) {
                        if(gAppSortCol == column) {
                            gAppSortAsc = !gAppSortAsc;
                        } else {
                            gAppSortCol = column;
                            // Start name columns A-Z, numeric columns high-to-low.
                            gAppSortAsc = (column == 0) ? 1 : 0;
                        }
                        gStatsForceRebuild = TRUE;
                        refreshStatsWindow();
                        setSortArrow(GetDlgItem(hwndDlg, IDC_STATS_APPS),
                                gAppSortCol, gAppSortAsc);
                    }
                }
            }
            return TRUE;
        case WM_DRAWITEM:
            if(wParam == IDC_STATS_HOURS) {
                if(gStatsChartMode == 1) {
                    drawStatsTrend((LPDRAWITEMSTRUCT)lParam);
                } else {
                    drawStatsHours((LPDRAWITEMSTRUCT)lParam);
                }
            } else if(wParam == IDC_STATS_HEATMAP) {
                drawStatsHeatmap((LPDRAWITEMSTRUCT)lParam);
            }
            return TRUE;
        case WM_APP_LANG_RESTART:
            MessageBoxW(hwndDlg, T(L"语言将在重启 TypeLens 后生效。"),
                    L"TypeLens", MB_OK | MB_ICONINFORMATION);
            return TRUE;
        case WM_CLOSE:
            ShowWindow(hwndDlg, SW_HIDE);
            return TRUE;
        case WM_DESTROY:
            KillTimer(hwndDlg, 1);
            if(hDlgStats == hwndDlg) {
                hDlgStats = NULL;
            }
            return TRUE;
    }
    return FALSE;
}

// --- about dialog ----------------------------------------------------------
static HFONT gAboutTitleFont = NULL;
static HICON gAboutIcon = NULL;
static BOOL gAboutOpen = FALSE;
static HWND gAboutDlg = NULL;

static void getAppVersion(LPWSTR buf, int cch) {
    wcscpy_s(buf, cch, L"" TYPELENS_VERSION_STRING);
    WCHAR exe[MAX_PATH];
    if(GetModuleFileNameW(NULL, exe, MAX_PATH) == 0) {
        return;
    }
    DWORD size = GetFileVersionInfoSizeW(exe, NULL);
    if(size == 0) {
        return;
    }
    std::vector<BYTE> data(size);
    if(!GetFileVersionInfoW(exe, 0, size, &data[0])) {
        return;
    }
    VS_FIXEDFILEINFO *vi = NULL;
    UINT len = 0;
    if(VerQueryValueW(&data[0], L"\\", (LPVOID *)&vi, &len) && vi) {
        swprintf_s(buf, cch, L"%u.%u.%u",
                HIWORD(vi->dwFileVersionMS), LOWORD(vi->dwFileVersionMS),
                HIWORD(vi->dwFileVersionLS));
    }
}

// Refreshes the update status line and the install button.
static void refreshAboutUpdate(HWND hwndDlg) {
    WCHAR version[32] = L"", error[256] = L"";
    int state = updateGetState(version, 32, error, 256);
    WCHAR current[64] = L"";
    getAppVersion(current, 64);
    WCHAR text[512];
    switch(state) {
        case UPDATE_STATE_CHECKING:
            wcscpy_s(text, T(L"正在检查更新..."));
            break;
        case UPDATE_STATE_UP_TO_DATE:
            swprintf_s(text, T(L"当前已是最新版本（v%s）。"), current);
            break;
        case UPDATE_STATE_AVAILABLE:
            swprintf_s(text, T(L"发现新版本 v%s（当前 v%s），可下载并自动安装。"),
                    version, current);
            break;
        case UPDATE_STATE_ERROR:
            swprintf_s(text, T(L"检查失败：%s"), error);
            break;
        default:
            wcscpy_s(text, T(L"点击「检查更新」查看是否有新版本。"));
            break;
    }
    SetDlgItemText(hwndDlg, IDC_ABOUT_UPDATE_STATUS, text);
    HWND install = GetDlgItem(hwndDlg, IDC_ABOUT_INSTALL);
    BOOL wantInstall = (state == UPDATE_STATE_AVAILABLE);
    if(IsWindowVisible(install) != wantInstall) {
        ShowWindow(install, wantInstall ? SW_SHOW : SW_HIDE);
    }
}

// Downloads the installer and restarts into it. Portable copies are pointed
// at the release page because the setup would install a second copy.
static void applyUpdate(LPCWSTR version) {
    if(!updateIsInstalledCopy()) {
        MessageBoxW(hMainWnd,
                T(L"便携版请打开下载页手动替换程序文件。\n安装版可以在「关于」窗口中直接更新。"),
                T(L"TypeLens 更新"), MB_OK | MB_ICONINFORMATION);
        updateOpenReleasePage(version);
        return;
    }
    WCHAR setup[MAX_PATH];
    if(!updateDownloadInstaller(hMainWnd, version, setup, MAX_PATH)) {
        return;
    }
    HINSTANCE r = ShellExecuteW(NULL, L"open", setup,
            L"/VERYSILENT /NORESTART /CLOSEAPPLICATIONS", NULL, SW_SHOWNORMAL);
    if((INT_PTR)r <= 32) {
        MessageBoxW(hMainWnd, T(L"无法启动安装程序，请打开下载页手动更新。"),
                T(L"TypeLens 更新"), MB_OK | MB_ICONWARNING);
        updateOpenReleasePage(version);
        return;
    }
    statsShutdown();
    removeTrayLockIcons();
    Shell_NotifyIcon(NIM_DELETE, &nid);
    ExitProcess(0);
}

static BOOL CALLBACK AboutWndProc(HWND hwndDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg) {
        case WM_INITDIALOG:
            {
                gAboutOpen = TRUE;
                gAboutDlg = hwndDlg;
                setDialogIcon(hwndDlg);
                HICON icon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCE(IDI_ICON1),
                        IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR);
                if(icon) {
                    gAboutIcon = icon;
                    SendDlgItemMessage(hwndDlg, IDC_ABOUT_ICON, STM_SETICON,
                            (WPARAM)icon, 0);
                }
                HFONT base = (HFONT)SendMessage(hwndDlg, WM_GETFONT, 0, 0);
                LOGFONT lf;
                ZeroMemory(&lf, sizeof(lf));
                if(base && GetObjectW(base, sizeof(lf), &lf)) {
                    lf.lfHeight = (LONG)(lf.lfHeight * 1.6);
                    lf.lfWeight = FW_BOLD;
                    gAboutTitleFont = CreateFontIndirectW(&lf);
                    if(gAboutTitleFont) {
                        SendDlgItemMessage(hwndDlg, IDC_ABOUT_TITLE, WM_SETFONT,
                                (WPARAM)gAboutTitleFont, TRUE);
                    }
                }
                WCHAR version[64], text[128];
                getAppVersion(version, 64);
                swprintf_s(text, T(L"版本 %s"), version);
                SetDlgItemText(hwndDlg, IDC_ABOUT_VERSION, text);

                CheckDlgButton(hwndDlg, IDC_ABOUT_AUTOUPDATE,
                        updateGetAutoUpdate() ? BST_CHECKED : BST_UNCHECKED);
                int days = updateGetFrequencyDays();
                int freqId = IDC_ABOUT_FREQ_7;
                if(days == 1) {
                    freqId = IDC_ABOUT_FREQ_1;
                } else if(days == 3) {
                    freqId = IDC_ABOUT_FREQ_3;
                } else if(days == 30) {
                    freqId = IDC_ABOUT_FREQ_30;
                }
                CheckDlgButton(hwndDlg, freqId, BST_CHECKED);
                BOOL autoUpdate = updateGetAutoUpdate();
                EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_1), autoUpdate);
                EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_3), autoUpdate);
                EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_7), autoUpdate);
                EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_30), autoUpdate);
                int language = langGetSetting();
                CheckDlgButton(hwndDlg, language == 0 ? IDC_ABOUT_LANG_AUTO
                        : (language == 1 ? IDC_ABOUT_LANG_ZH : IDC_ABOUT_LANG_EN),
                        BST_CHECKED);
                ShowWindow(GetDlgItem(hwndDlg, IDC_ABOUT_INSTALL), SW_HIDE);
                refreshAboutUpdate(hwndDlg);

                RECT rt;
                GetWindowRect(hwndDlg, &rt);
                int w = rt.right - rt.left;
                int h = rt.bottom - rt.top;
                int x = desktopRect.left
                        + ((desktopRect.right - desktopRect.left) - w) / 2;
                int y = desktopRect.top
                        + ((desktopRect.bottom - desktopRect.top) - h) / 2;
                SetWindowPos(hwndDlg, NULL, x, y, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return TRUE;
        case WM_COMMAND:
            switch(LOWORD(wParam)) {
                case IDC_ABOUT_CHECKUPDATE:
                    updateCheckAsync(TRUE);
                    refreshAboutUpdate(hwndDlg);
                    return TRUE;
                case IDC_ABOUT_INSTALL:
                    {
                        WCHAR version[32] = L"", error[256] = L"";
                        if(updateGetState(version, 32, error, 256) == UPDATE_STATE_AVAILABLE) {
                            applyUpdate(version);
                        }
                    }
                    return TRUE;
                case IDC_ABOUT_AUTOUPDATE:
                    {
                        BOOL enabled = IsDlgButtonChecked(hwndDlg, IDC_ABOUT_AUTOUPDATE) == BST_CHECKED;
                        updateSetAutoUpdate(enabled);
                        EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_1), enabled);
                        EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_3), enabled);
                        EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_7), enabled);
                        EnableWindow(GetDlgItem(hwndDlg, IDC_ABOUT_FREQ_30), enabled);
                    }
                    return TRUE;
                case IDC_ABOUT_FREQ_1:
                case IDC_ABOUT_FREQ_3:
                case IDC_ABOUT_FREQ_7:
                case IDC_ABOUT_FREQ_30:
                    {
                        int id = LOWORD(wParam);
                        int d = 7;
                        if(id == IDC_ABOUT_FREQ_1) {
                            d = 1;
                        } else if(id == IDC_ABOUT_FREQ_3) {
                            d = 3;
                        } else if(id == IDC_ABOUT_FREQ_30) {
                            d = 30;
                        }
                        updateSetFrequencyDays(d);
                    }
                    return TRUE;
                case IDC_ABOUT_LANG_AUTO:
                case IDC_ABOUT_LANG_ZH:
                case IDC_ABOUT_LANG_EN:
                    {
                        int id = LOWORD(wParam);
                        langSetSetting(id == IDC_ABOUT_LANG_AUTO ? 0
                                : (id == IDC_ABOUT_LANG_ZH ? 1 : 2));
                        PostMessageW(hwndDlg, WM_APP_LANG_RESTART, 0, 0);
                    }
                    return TRUE;
                case IDOK:
                case IDCANCEL:
                    EndDialog(hwndDlg, LOWORD(wParam));
                    return TRUE;
            }
            break;
        case WM_APP_LANG_RESTART:
            MessageBoxW(hwndDlg, T(L"语言将在重启 TypeLens 后生效。"),
                    L"TypeLens", MB_OK | MB_ICONINFORMATION);
            return TRUE;
        case WM_CLOSE:
            EndDialog(hwndDlg, IDCANCEL);
            return TRUE;
        case WM_DESTROY:
            gAboutOpen = FALSE;
            gAboutDlg = NULL;
            // If auto-update is on and a newer release was found while the
            // dialog was open, hand it back to the main window now that the
            // dialog is gone.
            if(updateGetAutoUpdate()) {
                WCHAR ver[32] = L"", err[256] = L"";
                if(updateGetState(ver, 32, err, 256) == UPDATE_STATE_AVAILABLE) {
                    PostMessageW(hMainWnd, WM_APP_UPDATE_AVAILABLE, 0, 0);
                }
            }
            if(gAboutTitleFont) {
                DeleteObject(gAboutTitleFont);
                gAboutTitleFont = NULL;
            }
            if(gAboutIcon) {
                DestroyIcon(gAboutIcon);
                gAboutIcon = NULL;
            }
            return TRUE;
    }
    return FALSE;
}
static void showAboutDialog() {
    DialogBoxW(hInstance, MAKEINTRESOURCE(IDD_DLGABOUT), hMainWnd,
            (DLGPROC)AboutWndProc);
}

LRESULT CALLBACK WindowFunc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    static POINT s_last_mouse;

    // Explorer broadcasts this after a restart; the tray icon has to be
    // registered again or it disappears for good.
    if(gTaskbarCreatedMsg != 0 && message == gTaskbarCreatedMsg) {
        restoreTrayIcons();
        return 0;
    }

    switch(message) {
        case WM_APP_TICKER_TICK:
            updateTrayLockIcons(FALSE);
            statsTick();
            updateTick();
            startFade();
            break;
        case WM_APP_PREVIEW_TICK:
            previewLabel();
            break;
        case WM_APP_SHOW_SETTINGS:
            showSettingsDialog();
            break;
        case WM_APP_UPDATE_STATE:
            if(gAboutDlg) {
                refreshAboutUpdate(gAboutDlg);
            }
            return 0;
        case WM_APP_UPDATE_AVAILABLE:
            {
                if(gAboutOpen) {
                    return 0;
                }
                WCHAR version[32] = L"", error[256] = L"";
                updateGetState(version, 32, error, 256);
                if(!version[0]) {
                    return 0;
                }
                if(updateGetAutoUpdate()) {
                    applyUpdate(version);
                    return 0;
                }
                TASKDIALOG_BUTTON buttons[3] = {
                    {100, T(L"查看更新")},
                    {101, T(L"打开下载页")},
                    {IDCANCEL, T(L"稍后")}
                };
                TASKDIALOGCONFIG cfg;
                ZeroMemory(&cfg, sizeof(cfg));
                cfg.cbSize = sizeof(cfg);
                cfg.hwndParent = hWnd;
                cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
                cfg.pszWindowTitle = T(L"TypeLens 更新");
                cfg.pszMainIcon = TD_INFORMATION_ICON;
                cfg.pszMainInstruction = T(L"发现新版本");
                WCHAR content[256];
                swprintf_s(content, T(L"最新版本 v%s，是否查看更新？"), version);
                cfg.pszContent = content;
                cfg.pButtons = buttons;
                cfg.cButtons = 3;
                cfg.nDefaultButton = 100;
                int choice = IDCANCEL;
                TaskDialogIndirect(&cfg, &choice, NULL, NULL);
                if(choice == 100) {
                    showAboutDialog();
                } else if(choice == 101) {
                    updateOpenReleasePage(version);
                } else {
                    updateSetSkipVersion(version);
                }
            }
            return 0;
        // trayicon
        case WM_CREATE:
            {
                gTaskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

                memset( &nid, 0, sizeof( nid ) );

                nid.cbSize              = sizeof( nid );
                nid.hWnd                = hWnd;
                nid.uID                 = IDI_TRAY;
                nid.uFlags              = NIF_ICON | NIF_MESSAGE | NIF_TIP;
                nid.uCallbackMessage    = WM_TRAYMSG;
                nid.hIcon = LoadIcon( hInstance, MAKEINTRESOURCE(IDI_ICON1));
                lstrcpy( nid.szTip, T(L"TypeLens 按键显示") );
                Shell_NotifyIcon( NIM_ADD, &nid );

                hPopMenu = CreatePopupMenu();
                AppendMenu( hPopMenu, MF_STRING, MENU_CONFIG,  T(L"设置(&S)...") );
                AppendMenu( hPopMenu, MF_STRING, MENU_STATS,   T(L"统计(&T)...") );
                AppendMenu( hPopMenu, MF_STRING, MENU_RESTORE,  T(L"恢复默认设置(&R)") );
                AppendMenu( hPopMenu, MF_SEPARATOR, 0, NULL );
                AppendMenu( hPopMenu, MF_STRING, MENU_SHOWKEYS, T(L"显示按键(&D)") );
                AppendMenu( hPopMenu, MF_STRING, MENU_SOUNDMUTE, T(L"静音音效(&M)") );
                AppendMenu( hPopMenu, MF_STRING, MENU_AUTOSTART, T(L"开机自启(&A)") );
                AppendMenu( hPopMenu, MF_SEPARATOR, 0, NULL );
                AppendMenu( hPopMenu, MF_STRING, MENU_TRAY_NUM,  T(L"显示小键盘灯(&N)") );
                AppendMenu( hPopMenu, MF_STRING, MENU_TRAY_CAPS, T(L"显示大小写灯(&C)") );
                AppendMenu( hPopMenu, MF_SEPARATOR, 0, NULL );
                AppendMenu( hPopMenu, MF_STRING, MENU_OSK, T(L"打开屏幕键盘(&K)") );
                AppendMenu( hPopMenu, MF_SEPARATOR, 0, NULL );
                AppendMenu( hPopMenu, MF_STRING, MENU_ABOUT, T(L"关于(&A)...") );
                AppendMenu( hPopMenu, MF_SEPARATOR, 0, NULL );
#ifdef _DEBUG
                AppendMenu( hPopMenu, MF_STRING, MENU_REPLAY,  L"重放(&P)" );
#endif
                AppendMenu( hPopMenu, MF_STRING, MENU_EXIT,    T(L"退出(&X)") );
                SetMenuDefaultItem( hPopMenu, MENU_CONFIG, FALSE );
            }
            break;
        case WM_TRAYMSG:
            {
                switch ( lParam )
                {
                    case WM_RBUTTONUP:
                        {
                            POINT pnt;
                            GetCursorPos( &pnt );
                            SetForegroundWindow( hWnd ); // needed to get keyboard focus
                            TrackPopupMenu( hPopMenu, TPM_LEFTALIGN, pnt.x, pnt.y, 0, hWnd, NULL );
                        }
                        break;
                    case WM_LBUTTONDBLCLK:
                        SendMessage( hWnd, WM_COMMAND, MENU_CONFIG, 0 );
                        return 0;
                }
            }
            break;
        case WM_COMMAND:
            {
                switch ( LOWORD( wParam ) )
                {
                    case MENU_CONFIG:
                        showSettingsDialog();
                        break;
                    case MENU_STATS:
                        showStatsDialog();
                        break;
                    case MENU_ABOUT:
                        showAboutDialog();
                        break;
                    case MENU_SHOWKEYS:
                        setDisplayEnabled(!displayEnabled);
                        break;
                    case MENU_RESTORE:
                        DeleteFile(iniFile);
                        loadSettings();
                        updateCanvasSize(deskOrigin);
                        createCanvas();
                        prepareLabels();
                        updateTrayLockIcons(TRUE);
                        break;
                    case MENU_TRAY_NUM:
                        trayNumLockIcon = !trayNumLockIcon;
                        writeSettingInt(L"trayNumLockIcon", trayNumLockIcon);
                        updateTrayLockIcons(TRUE);
                        if(hDlgSettings) {
                            CheckDlgButton(hDlgSettings, IDC_TRAYNUMLOCK,
                                    trayNumLockIcon ? BST_CHECKED : BST_UNCHECKED);
                        }
                        break;
                    case MENU_TRAY_CAPS:
                        trayCapsLockIcon = !trayCapsLockIcon;
                        writeSettingInt(L"trayCapsLockIcon", trayCapsLockIcon);
                        updateTrayLockIcons(TRUE);
                        if(hDlgSettings) {
                            CheckDlgButton(hDlgSettings, IDC_TRAYCAPSLOCK,
                                    trayCapsLockIcon ? BST_CHECKED : BST_UNCHECKED);
                        }
                        break;
                    case MENU_SOUNDMUTE:
                        setSoundMuted(!soundMuted);
                        break;
                    case MENU_AUTOSTART:
                        if(!setAutoStart(!autoStartEnabled)) {
                            MessageBox(hWnd, T(L"无法修改开机启动项。"), L"TypeLens",
                                    MB_OK | MB_ICONWARNING);
                        } else {
                            syncTrayMenuChecks();
                            if(hDlgSettings) {
                                CheckDlgButton(hDlgSettings, IDC_AUTOSTART,
                                        autoStartEnabled ? BST_CHECKED : BST_UNCHECKED);
                            }
                        }
                        break;
                    case MENU_OSK:
                        openOnScreenKeyboard();
                        break;
#ifdef _DEBUG
                    case MENU_REPLAY:
                        {
                            if(replayStatus == 1) {
                                replayStatus = 2;
                                ModifyMenu( hPopMenu, MENU_REPLAY, MF_STRING, MENU_REPLAY, L"重放(&P)");
                            } else {
                                OPENFILENAME ofn;
                                ZeroMemory(&ofn, sizeof(OPENFILENAME));
                                ofn.lStructSize = sizeof(ofn);
                                ofn.hwndOwner   = NULL;
                                ofn.hInstance   = hInstance;
                                ofn.lpstrFile   = recordFN;
                                ofn.nMaxFile    = sizeof(recordFN);
                                ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST;
                                if(GetOpenFileName(&ofn)) {
                                    unsigned long id = 1;
                                    CreateThread(NULL,0,replay,recordFN,0,&id);
                                    ModifyMenu( hPopMenu, MENU_REPLAY, MF_STRING, MENU_REPLAY, L"停止重放(&P)");
                                }
                            }
                        }
                        break;
#endif
                    case MENU_EXIT:
                        statsShutdown();
                        removeTrayLockIcons();
                        Shell_NotifyIcon( NIM_DELETE, &nid );
                        ExitProcess(0);
                        break;
                    default:
                        break;
                }
            }
            break;
        case WM_DESTROY:
            removeTrayLockIcons();
            Shell_NotifyIcon( NIM_DELETE, &nid );
            PostQuitMessage(0);
            break;
        case WM_DISPLAYCHANGE:
            {
                MONITORINFO mi;
                GetWorkAreaByOrigin(deskOrigin, mi);
                CopyMemory(&desktopRect, &mi.rcWork, sizeof(RECT));
                if(tickerMode) {
                    deskOrigin.x = desktopRect.right;
                    deskOrigin.y = desktopRect.bottom;
                }
                MoveWindow(hMainWnd, desktopRect.left, desktopRect.top, 1, 1, TRUE);
                fixDeskOrigin();
                updateCanvasSize(deskOrigin);
                createCanvas();
                prepareLabels();
                updateTrayLockIcons(TRUE);
            }
            break;
        // hold mouse to move
        case WM_LBUTTONDOWN:
            SetCapture(hWnd);
            GetCursorPos(&s_last_mouse);
            showTimer.Stop();
            break;
        case WM_MOUSEMOVE:
            if (GetCapture()==hWnd)
            {
                POINT p;
                GetCursorPos(&p);
                int dx= p.x - s_last_mouse.x;
                int dy= p.y - s_last_mouse.y;
                if (dx||dy)
                {
                    s_last_mouse=p;
                    positionOrigin(0, p);
                }
            }
            break;
        case WM_LBUTTONUP:
            ReleaseCapture();
            showTimer.Start(100);
            break;
        case WM_DPICHANGED:
            // Follow Windows' suggested rect when the window moves between
            // monitors with different scaling factors.
            {
                const RECT *suggested = (const RECT *)lParam;
                SetWindowPos(hWnd, NULL, suggested->left, suggested->top,
                        suggested->right - suggested->left,
                        suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
            }
            break;
        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}
ATOM MyRegisterClassEx(HINSTANCE hInst, LPCWSTR className, WNDPROC wndProc) {
    WNDCLASSEX wcl;
    wcl.cbSize = sizeof(WNDCLASSEX);
    wcl.hInstance = hInst;
    wcl.lpszClassName = className;
    wcl.lpfnWndProc = wndProc;
    wcl.style = CS_DBLCLKS;
    wcl.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wcl.hIconSm = LoadIcon(NULL, IDI_WINLOGO);
    wcl.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcl.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    wcl.lpszMenuName = NULL;
    wcl.cbWndExtra = 0;
    wcl.cbClsExtra = 0;

    return RegisterClassEx(&wcl);
}
void CreateMiniDump( LPEXCEPTION_POINTERS lpExceptionInfo) {
    // Open a file
    HANDLE hFile = CreateFile(L"MiniDump.dmp", GENERIC_READ | GENERIC_WRITE,
        0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if ( hFile != NULL &&  hFile != INVALID_HANDLE_VALUE ) {

        // Create the minidump
        MINIDUMP_EXCEPTION_INFORMATION mdei;
        mdei.ThreadId          = GetCurrentThreadId();
        mdei.ExceptionPointers = lpExceptionInfo;
        mdei.ClientPointers    = FALSE;

        MINIDUMP_TYPE mdt      = MiniDumpNormal;
        BOOL retv = MiniDumpWriteDump( GetCurrentProcess(), GetCurrentProcessId(),
            hFile, mdt, ( lpExceptionInfo != 0 ) ? &mdei : 0, 0, 0);

        if ( !retv ) {
            printf( ("MiniDumpWriteDump failed. Error: %u \n"), GetLastError() );
        } else {
            printf( ("Minidump created.\n") );
        }

        // Close the file
        CloseHandle( hFile );

    } else {
        printf( ("CreateFile failed. Error: %u \n"), GetLastError() );
    }
}

LONG __stdcall MyUnhandledExceptionFilter(PEXCEPTION_POINTERS pExceptionInfo)
{
    CreateMiniDump(pExceptionInfo);
    return EXCEPTION_EXECUTE_HANDLER;
}

// ---------------------------------------------------------------------------
// Command line: --version / --help
// The app is a GUI subsystem binary, so only write when the process actually
// has somewhere to write to (started from cmd/PowerShell or with a redirected
// handle). When launched normally there is no console and nothing is printed.
// ---------------------------------------------------------------------------
static void writeConsole(LPCWSTR text) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if(h == NULL || h == INVALID_HANDLE_VALUE) {
        AttachConsole(ATTACH_PARENT_PROCESS);
        h = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if(h == NULL || h == INVALID_HANDLE_VALUE) {
        return;
    }
    int len = (int)wcslen(text);
    DWORD written = 0;
    if(GetFileType(h) == FILE_TYPE_CHAR) {
        WriteConsoleW(h, text, (DWORD)len, &written, NULL);
        return;
    }
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text, len, NULL, 0, NULL, NULL);
    if(bytes <= 0) {
        return;
    }
    std::vector<char> buf((size_t)bytes);
    WideCharToMultiByte(CP_UTF8, 0, text, len, &buf[0], bytes, NULL, NULL);
    WriteFile(h, &buf[0], (DWORD)bytes, &written, NULL);
}

// Returns TRUE when the command line was handled and the process should exit.
static BOOL handleCommandLine(int *exitCode) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if(argv == NULL) {
        return FALSE;
    }
    BOOL handled = FALSE;
    if(argc >= 2) {
        LPCWSTR arg = argv[1];
        if(!_wcsicmp(arg, L"--version") || !_wcsicmp(arg, L"-v")) {
            writeConsole(L"TypeLens " TYPELENS_VERSION_STRING "\n");
            *exitCode = 0;
            handled = TRUE;
        } else if(!_wcsicmp(arg, L"--help") || !_wcsicmp(arg, L"-h")
                || !_wcsicmp(arg, L"/?")) {
            writeConsole(L"TypeLens " TYPELENS_VERSION_STRING "\n"
                L"Enhanced keystroke visualizer for Windows.\n\n"
                L"Usage: typelens.exe [options]\n\n"
                L"  -v, --version  Show the version and exit\n"
                L"  -h, --help     Show this help and exit\n\n"
                L"Without options TypeLens runs in the notification area.\n");
            *exitCode = 0;
            handled = TRUE;
        }
    }
    LocalFree(argv);
    return handled;
}

int WINAPI WinMain(HINSTANCE hThisInst, HINSTANCE hPrevInst,
        LPSTR lpszArgs, int nWinMode)
{
    MSG        msg;

    hInstance = hThisInst;

    int cmdExit = 0;
    if(handleCommandLine(&cmdExit)) {
        return cmdExit;
    }

    HANDLE hSingleInstance = CreateMutexW(NULL, FALSE, L"Local\\TypeLens_SingleInstance");
    if(hSingleInstance && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(szWinName, szWinName);
        if(existing) {
            PostMessageW(existing, WM_APP_SHOW_SETTINGS, 0, 0);
        }
        CloseHandle(hSingleInstance);
        return 0;
    }

    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_LINK_CLASS|ICC_LISTVIEW_CLASSES|ICC_PAGESCROLLER_CLASS
        |ICC_PROGRESS_CLASS|ICC_STANDARD_CLASSES|ICC_TAB_CLASSES|ICC_TREEVIEW_CLASSES
        |ICC_UPDOWN_CLASS|ICC_USEREX_CLASSES|ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icex);

    GetModuleFileName(NULL, iniFile, MAX_PATH);
    iniFile[wcslen(iniFile)-4] = '\0';
    wcscat_s(iniFile, MAX_PATH, L".ini");
    langInit(iniFile);
#ifdef _DEBUG
    wcscpy_s(capFile, MAX_PATH, iniFile);
    capFile[wcslen(capFile)-4] = '\0';
    wcscat_s(capFile, MAX_PATH, L".cap");

    wcscpy_s(logFile, MAX_PATH, iniFile);
    logFile[wcslen(logFile)-4] = '\0';
    wcscat_s(logFile, MAX_PATH, L".txt");
    errno_t err = _wfopen_s(&capStream, capFile, L"wb");
    err = _wfopen_s(&logStream, logFile, L"a");
#endif

    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR           gdiplusToken;
    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    if(!MyRegisterClassEx(hThisInst, szWinName, WindowFunc)) {
        MessageBox(NULL, L"Could not register window class", L"Error", MB_OK);
        return 0;
    }

    hMainWnd = CreateWindowEx(
            WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            szWinName,
            szWinName,
            WS_POPUP,
            0, 0,            //X and Y position of window
            1, 1,            //Width and height of window
            NULL,
            NULL,
            hThisInst,
            NULL
            );
    if( !hMainWnd)    {
        MessageBox(NULL, L"Could not create window", L"Error", MB_OK);
        return 0;
    }

    loadSettings();
    statsInit(iniFile);
    updateInit(hMainWnd, iniFile);
    autoStartEnabled = queryAutoStart();
    if(autoStartEnabled) {
        // Refresh the Run entry in case the exe was moved since last time.
        setAutoStart(TRUE);
    }
    updateTrayLockIcons(TRUE);
    updateCanvasSize(deskOrigin);
    hDlgSettings = CreateDialog(hThisInst, MAKEINTRESOURCE(IDD_DLGSETTINGS), NULL, (DLGPROC)SettingsWndProc);
    hDlgStats = CreateDialog(hThisInst, MAKEINTRESOURCE(IDD_DLGSTATS), NULL, (DLGPROC)StatsWndProc);
    MyRegisterClassEx(hThisInst, L"STAMP", DraggableWndProc);
    hWndStamp = CreateWindowEx(
            WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            L"STAMP", L"STAMP", WS_POPUP,
            0, 0, 1, 1,
            NULL, NULL, hThisInst, NULL);

    if (!RegisterHotKey( NULL, 1, tcModifiers | MOD_NOREPEAT, tcKey)) {
        MessageBox(NULL, T(L"无法注册快捷键，请到设置中重新定义显示开关的快捷键。"), T(L"警告"), MB_OK|MB_ICONWARNING);
    }
    UpdateWindow(hMainWnd);

    createCanvas();
    prepareLabels();
    ShowWindow(hMainWnd, SW_SHOW);

    showTimer.OnTimedEvent = postTickerTick;
    showTimer.Start(SHOWTIMER_INTERVAL);
    previewTimer.OnTimedEvent = postPreviewTick;

    kbdhook = SetWindowsHookEx(WH_KEYBOARD_LL, LLKeyboardProc, hThisInst, NULL);
    moshook = SetWindowsHookEx(WH_MOUSE_LL, LLMouseProc, hThisInst, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0,_WRITE_ABORT_MSG);
    SetUnhandledExceptionFilter(MyUnhandledExceptionFilter);

    while( GetMessage(&msg, NULL, 0, 0) )    {
        if (msg.message == WM_HOTKEY) {
            setDisplayEnabled(!displayEnabled);
        } else {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    UnhookWindowsHookEx(kbdhook);
    UnhookWindowsHookEx(moshook);
    statsShutdown();
    UnregisterHotKey(NULL, 1);
    delete gCanvas;
    delete fontPlus;
    delete iconFontPlus;
    delete legendFontPlus;
#ifdef _DEBUG
    fclose(capStream);
    fclose(logStream);
#endif

    GdiplusShutdown(gdiplusToken);
    return msg.wParam;
}
