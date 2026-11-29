// Copyright © 2014 Brook Hong. All Rights Reserved.
//

#include <stdio.h>
#include <stdlib.h>
#include <Windows.h>

#include "keylog.h"
#include "stats.h"
#include "lang.h"

struct Key {
    int val;
    LPCWSTR label;
};
struct Key specialKeys[] = {
    {0x08, L"退格"},                 // back
    {0x09, L"Tab"},
    {0x0C, L"清除"},
    {0x0D, L"回车"},              // enter
    {0x10, L"Shift"},
    {0x11, L"Ctrl"},
    {0x12, L"Alt"},
    {0x13, L"暂停"},
    {0x14, L"大写锁定"},
    {0x15, L"假名"},
    {0x17, L"Junja"},
    {0x18, L"Final"},
    {0x19, L"汉字"},
    {0x1B, L"Esc"},               // escape
    {0x1C, L"转换"},
    {0x1D, L"不转换"},
    {0x1E, L"接受"},
    {0x1F, L"模式切换"},
    {0x20, L"空格"},              // space
    {0x21, L"上一页"},
    {0x22, L"下一页"},
    {0x23, L"行尾"},
    {0x24, L"行首"},
    {0x25, L"\u2190"},              // left
    {0x26, L"\u2191"},              // up
    {0x27, L"\u2192"},              // right
    {0x28, L"\u2193"},              // down
    {0x29, L"选择"},
    {0x2A, L"打印"},
    {0x2B, L"执行"},
    {0x2C, L"截图"},
    {0x2D, L"插入"},
    {0x2E, L"删除"},
    {0x2F, L"帮助"},
    {0x5B, L"Win"},
    {0x5C, L"Win"},
    {0x5D, L"菜单"},
    {0x5F, L"睡眠"},
    {0x6A, L"乘"},
    {0x6B, L"加"},
    {0x6C, L"分隔符"},
    {0x6D, L"减"},
    {0x6E, L"小数点"},
    {0x6F, L"除"},
    {0x70, L"F1"},
    {0x71, L"F2"},
    {0x72, L"F3"},
    {0x73, L"F4"},
    {0x74, L"F5"},
    {0x75, L"F6"},
    {0x76, L"F7"},
    {0x77, L"F8"},
    {0x78, L"F9"},
    {0x79, L"F10"},
    {0x7A, L"F11"},
    {0x7B, L"F12"},
    {0x7C, L"F13"},
    {0x7D, L"F14"},
    {0x7E, L"F15"},
    {0x7F, L"F16"},
    {0x80, L"F17"},
    {0x81, L"F18"},
    {0x82, L"F19"},
    {0x83, L"F20"},
    {0x84, L"F21"},
    {0x85, L"F22"},
    {0x86, L"F23"},
    {0x87, L"F24"},
    {0x90, L"数字锁定"},
    {0x91, L"滚动锁定"},
    {0xA0, L"Shift"},
    {0xA1, L"Shift"},
    {0xA2, L"Ctrl"},
    {0xA3, L"Ctrl"},
    {0xA4, L"Alt"},
    {0xA5, L"Alt"},
    {0xA6, L"浏览器后退"},
    {0xA7, L"浏览器前进"},
    {0xA8, L"浏览器刷新"},
    {0xA9, L"浏览器停止"},
    {0xAA, L"浏览器搜索"},
    {0xAB, L"浏览器收藏"},
    {0xAC, L"浏览器主页"},
    {0xAD, L"静音"},
    {0xAE, L"音量减"},
    {0xAF, L"音量加"},
    {0xB0, L"下一曲"},
    {0xB1, L"上一曲"},
    {0xB2, L"停止播放"},
    {0xB3, L"播放/暂停"},
    {0xB4, L"打开邮件"},
    {0xB5, L"媒体选择"},
    {0xB6, L"应用1"},
    {0xB7, L"应用2"},
    {0xBA, L"OEM_1"},
    {0xBB, L"OEM_PLUS"},
    {0xBC, L"OEM_COMMA"},
    {0xBD, L"OEM_MINUS"},
    {0xBE, L"OEM_PERIOD"},
    {0xBF, L"OEM_2"},
    {0xC0, L"OEM_3"},
    {0xDB, L"OEM_4"},
    {0xDC, L"OEM_5"},
    {0xDD, L"OEM_6"},
    {0xDE, L"OEM_7"},
    {0xDF, L"OEM_8"},
    {0xE2, L"OEM_102"},
    {0xE5, L"PROCESSKEY"},
    {0xE7, L"PACKET"},
    {0xF6, L"ATTN"},
    {0xF7, L"CRSEL"},
    {0xF8, L"EXSEL"},
    {0xF9, L"EREOF"},
    {0xFA, L"PLAY"},
    {0xFB, L"ZOOM"},
    {0xFC, L"NONAME"},
    {0xFD, L"PA1"},
    {0xFE, L"OEM_CLEAR"}
};

size_t nSpecialKeys = sizeof(specialKeys) / sizeof(Key);

LPCWSTR mouseActions[] = {
    L"鼠标移动",
    L"左键按下",
    L"左键松开",
    L"左键双击",
    L"右键按下",
    L"右键松开",
    L"右键双击",
    L"中键按下",
    L"中键松开",
    L"中键双击",
    L"滚轮",
    L"侧键按下",
    L"侧键松开",
    L"侧键双击",
    L"横向滚轮"
};
LPCWSTR mouseClicks[] = {
    L"左键",
    L"右键",
    L"中键"
};
LPCWSTR mouseDblClicks[] = {
    L"左键双击",
    L"右键双击",
    L"中键双击"
};

size_t nMouseActions = sizeof(mouseActions) / sizeof(LPCWSTR);

extern int keyIconStyle;

static LPCWSTR mouseActionIcons[] = {
    L"✥",      // move
    L"☜↓",     // left down
    L"☜↑",     // left up
    L"☜☜",     // left double click
    L"☞↓",     // right down
    L"☞↑",     // right up
    L"☞☞",     // right double click
    L"☝↓",     // middle down
    L"☝↑",     // middle up
    L"☝☝",     // middle double click
    L"⤒",      // wheel up
    L"◁↓",     // side button down
    L"◁↑",     // side button up
    L"◁◁",     // side button double click
    L"↔"       // horizontal wheel
};
static LPCWSTR mouseClickIcons[] = { L"☜", L"☞", L"☝" };
static LPCWSTR mouseDblClickIcons[] = { L"☜☜", L"☞☞", L"☝☝" };

static LPCWSTR getMouseActionLabel(UINT idx) {
    if(keyIconStyle && idx < nMouseActions) {
        return mouseActionIcons[idx];
    }
    return T(mouseActions[idx]);
}
static LPCWSTR getMouseClickLabel(UINT idx, BOOL dbl) {
    if(idx > 2) {
        idx = 0;
    }
    if(keyIconStyle) {
        return dbl ? mouseDblClickIcons[idx] : mouseClickIcons[idx];
    }
    return T(dbl ? mouseDblClicks[idx] : mouseClicks[idx]);
}

extern BOOL visibleShift;
extern BOOL visibleModifier;
extern BOOL mouseCapturing;
extern BOOL mouseCapturingMod;
extern BOOL keyAutoRepeat;
extern BOOL mergeMouseActions;
extern BOOL onlyCommandKeys;
extern BOOL displayEnabled;
extern BOOL capsLockOn;
extern BOOL numLockOn;
extern WCHAR comboChars[3];
extern BOOL positioning;
extern WCHAR deferredLabel[64];
HHOOK kbdhook, moshook;
void showText(LPCWSTR text, int behavior = 0);
void playKeySound(UINT vk, BOOL special);
void playMouseSound();
void fadeLastLabel(BOOL weither);
void positionOrigin(int action, POINT &pt);

#ifdef _DEBUG
#include <sstream>
void log(const std::stringstream & line);
#endif
LPCWSTR GetSymbolFromVK(UINT vk, UINT sc, BOOL mod, HKL hklLayout) {
    static WCHAR symbol[32];
    BYTE btKeyState[256];
    WORD Symbol = 0;
    WCHAR cc[2];
    if(mod) {
        ZeroMemory(btKeyState, sizeof(btKeyState));
    } else {
        for(int i = 0; i < 256; i++) {
            btKeyState[i] = (BYTE)GetKeyState(i);
        }
    }
    int rr = ToUnicodeEx(vk, sc, btKeyState, cc, 2, 0, hklLayout);
#ifdef _DEBUG
    WCHAR ss[KL_NAMELENGTH];
    GetKeyboardLayoutName(ss);
    std::wstring wide(ss);
    std::string str( wide.begin(), wide.end() );
    std::stringstream line;
    line << vk << ":" << rr << ":" << sc << "\n";
    // log(line);
#endif
    if(rr > 0) {
        if(!visibleShift && mod && GetKeyState(VK_SHIFT) < 0) {
            // prefix "Shift - " only when Ctrl or Alt is hold (mod as TRUE)
            swprintf(symbol, 32, L"⇧ Shift %c %s", comboChars[1], cc);
        } else {
            swprintf(symbol, 32, L"%s", cc);
            symbol[rr] = L'\0';
        }
        return symbol;
    }
    return NULL;
}
static LPCWSTR getSpecialKeyLegend(UINT vk) {
    switch(vk) {
        case 0x08: return L"← Backspace";
        case 0x09: return L"⇥ Tab";
        case 0x0C: return L"Clear";
        case 0x0D: return L"↵ Enter";
        case 0x10:
        case 0xA0:
        case 0xA1: return L"⇧ Shift";
        case 0x11:
        case 0xA2:
        case 0xA3: return L"Ctrl";
        case 0x12:
        case 0xA4:
        case 0xA5: return L"Alt";
        case 0x13: return L"Pause";
        case 0x14: return L"Caps Lock";
        case 0x20: return L"␣";
        case 0x21: return L"PgUp";
        case 0x22: return L"PgDn";
        case 0x23: return L"End";
        case 0x24: return L"Home";
        case 0x2A: return L"PrtSc";
        case 0x2C: return L"PrtSc";
        case 0x2D: return L"Ins";
        case 0x2E: return L"→ Del";
        case 0x5B:
        case 0x5C: return L"Win";
        case 0x5D: return L"Menu";
        case 0x5F: return L"Sleep";
        case 0x90: return L"Num Lock";
        case 0x91: return L"Scroll Lock";
        default: return NULL;
    }
}LPCWSTR getSpecialKey(UINT vk) {
    static WCHAR unknown[32];
    for (size_t i=0; i < nSpecialKeys; ++i) {
        if(specialKeys[i].val == vk) {
            if(keyIconStyle) {
                LPCWSTR icon = getSpecialKeyLegend(vk);
                if(icon) {
                    return icon;
                }
            }
            return T(specialKeys[i].label);
        }
    }
    swprintf(unknown, 32, L"0x%02x", vk);
    return unknown;
}
void addBracket(LPWSTR str) {
    WCHAR tmp[64];
    if(wcslen(comboChars) > 2) {
        swprintf(tmp, 64, L"%s", str);
        swprintf(str, 64, L"%c%s%c", comboChars[0], tmp, comboChars[2]);
    }
}
LPCWSTR getModSpecialKey(UINT vk, BOOL mod = FALSE) {
    static WCHAR modsk[64];
    if( vk == 0xA0 || vk == 0xA1) {
        if(!mod) {
            // show nothing if press SHIFT only
            return NULL;
        } else {
            wcscpy_s(modsk, 64, L"⇧ Shift");
        }
    } else {
        WCHAR tmp[64];
        LPCWSTR sk = getSpecialKey(vk);
        if(!visibleShift && GetKeyState(VK_SHIFT) < 0) {
            // prefix "Shift - "
            swprintf(tmp, 64, L"⇧ Shift %c %s", comboChars[1], sk);
            sk= tmp;
        }
        if(!mod && !keyIconStyle && wcslen(sk) > 1) {
            // if the special key is not used with modifierkey, and has not been replaced with visible symbol
            // then surround it with <>
            swprintf(modsk, 64, L"%s", sk);
            addBracket(modsk);
        } else {
            swprintf(modsk, 64, L"%s", sk);
        }
    }

    return modsk;
}

// remove a modifier vk from modifierkeys
// for example, remove "Alt" from "Ctrl - Alt"
void cleanModifier(UINT vk, LPWSTR modifierkeys) {
    WCHAR tmp[64];
    LPCWSTR ck = getSpecialKey(vk);
    LPWSTR p = wcsstr(modifierkeys, ck);
    if(p == modifierkeys) {
        if(wcslen(modifierkeys) == wcslen(p)) {
            // current key is the only modifier
            modifierkeys[0] = '\0';
        } else {
            // remove current key and the " - " after it
            // sizeof(" - ") == 4
            wcscpy_s(tmp, 64, modifierkeys+wcslen(ck)+4);
            wcscpy_s(modifierkeys, 64, tmp);
        }
    } else if(p) {
        // get rid of all after current key including the delimiter
        *(p-3) = '\0';
    }
}

static WCHAR modifierkey[64] = L"\0";
static BOOL modifierUsed = FALSE;
LRESULT CALLBACK LLKeyboardProc(int nCode, WPARAM wp, LPARAM lp)
{
    KBDLLHOOKSTRUCT k = *(KBDLLHOOKSTRUCT *)lp;
    WCHAR c[64] = L"\0";
    WCHAR tmp[64] = L"\0";
    const WCHAR * theKey = NULL;

    if(nCode < 0)
        return CallNextHookEx(kbdhook, nCode, wp, lp);

    // Mirror the physical lock LEDs for the optional tray status icons.
    // Only toggle on the initial key-down edge so auto-repeat cannot flip the
    // state multiple times while the key is held.
    static BOOL capsDown = FALSE, numDown = FALSE;
    if(k.vkCode == VK_CAPITAL) {
        if(k.flags & LLKHF_UP) {
            capsDown = FALSE;
        } else if(!capsDown) {
            capsLockOn = !capsLockOn;
            capsDown = TRUE;
        }
    } else if(k.vkCode == VK_NUMLOCK) {
        if(k.flags & LLKHF_UP) {
            numDown = FALSE;
        } else if(!numDown) {
            numLockOn = !numLockOn;
            numDown = TRUE;
        }
    }

    statsOnKey(k.vkCode, (k.flags & LLKHF_UP) ? TRUE : FALSE,
            (k.flags & LLKHF_INJECTED) ? TRUE : FALSE);

    // The display switch only gates the on-screen labels (showText). The rest
    // of this pipeline still runs so key sounds keep playing while hidden.
    static DWORD lastvk = 0;

    UINT spk = visibleShift ? 0xA0 : 0xA2;
    GUITHREADINFO Gti;
    ::ZeroMemory ( &Gti,sizeof(GUITHREADINFO));
    Gti.cbSize = sizeof( GUITHREADINFO );
    ::GetGUIThreadInfo(0,&Gti);
    DWORD dwThread = ::GetWindowThreadProcessId(Gti.hwndActive, 0);
    HKL hklLayout = ::GetKeyboardLayout(dwThread);
    UINT isDeadKey = ((MapVirtualKeyEx(k.vkCode, MAPVK_VK_TO_CHAR, hklLayout) & 0x80000000) >> 31);
    if(isDeadKey) {
        // GetKeyboardState(btKeyState);
        // for(int i = 0; i < 256; i++) {
            // btKeyState[i] = (BYTE)GetKeyState(i);
        // }
        // deadKeyPressed = TRUE;
    } else if(wp == WM_KEYUP || wp == WM_SYSKEYUP) {
        lastvk = 0;
        fadeLastLabel(TRUE);
        if(k.vkCode >= spk && k.vkCode <= 0xA5 ||
                k.vkCode == 0x5B || k.vkCode == 0x5C) {
            cleanModifier(k.vkCode, modifierkey);
            modifierUsed = FALSE;
        }
    } else if(wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN) {
        if(displayEnabled && !keyAutoRepeat && lastvk == k.vkCode) {
            fadeLastLabel(FALSE);
            return TRUE;
        }
        int fin = 0;
        if(k.vkCode >= spk && k.vkCode <= 0xA5 ||          // ctrl / alt
                k.vkCode == 0x5B || k.vkCode == 0x5C) {     // win
            LPCWSTR ck = getSpecialKey(k.vkCode);
            if(modifierkey[0] == '\0') {
                wcscpy_s(modifierkey, 64, ck);
            } else if(!wcsstr(modifierkey, ck)) {
                wcscpy_s(tmp, 64, modifierkey);
                swprintf(modifierkey, 64, L"%s %c %s", tmp, comboChars[1], ck);
            }
            if(!modifierUsed && visibleModifier) {
                swprintf(c, 64, L"%s", modifierkey);
                if(!keyIconStyle) {
                    addBracket(c);
                }
                if(lastvk == k.vkCode) {
                    showText(c, 2);
                } else {
                    showText(c, 1);
                }
            }
        } else {
            WORD a = 0;
            BOOL mod = modifierkey[0] != '\0';
            if(k.vkCode == 0x08 || k.vkCode == 0x09 || k.vkCode == 0x0D || k.vkCode == 0x1B || k.vkCode == 0x20) {
                // for <BS>/<Tab>/<ENTER>/<ESC>/<SPACE>, treat them as specialKeys
                theKey = getModSpecialKey(k.vkCode, mod);
                fin = 1;
            } else if( !(theKey = GetSymbolFromVK(k.vkCode, k.scanCode, mod, hklLayout))) {
                // otherwise try to translate with ToAsciiEx
                // if fails to translate with ToAsciiEx, then treat it as specialKeys
                theKey = getModSpecialKey(k.vkCode, mod);
                fin = 1;
            }

            if(theKey) {
                if(mod) {
                    fin = 1;
                    swprintf(tmp, 64, L"%s %c %s", modifierkey, comboChars[1], theKey);
                    if(!keyIconStyle) {
                        addBracket(tmp);
                    }
                    theKey = tmp;
                }
                if(fin || !onlyCommandKeys) {
                    playKeySound(k.vkCode, fin ? TRUE : FALSE);
                    showText(theKey, fin);
                }
            }
        }
        lastvk = k.vkCode;
    }

    return CallNextHookEx(kbdhook, nCode, wp, lp);
}

LRESULT CALLBACK LLMouseProc(int nCode, WPARAM wp, LPARAM lp)
{
    WCHAR c[64] = L"\0";
    WCHAR tmp[64] = L"\0";

    UINT idx = wp - WM_MOUSEFIRST;
    int behavior = 1;
    static DWORD mouseButtonDown = 0;
    static DWORD lastClick = 0;
    BOOL holdButton = FALSE;
    if(nCode == HC_ACTION && !positioning && idx > 0) {
        MSLLHOOKSTRUCT* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lp);
        if(!(ms->flags & LLMHF_INJECTED)) {
            statsOnMouse((int)idx);
        }
    }
    if(positioning) {
        MSLLHOOKSTRUCT* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lp);
        positionOrigin(idx, ms->pt);
    } else if ((mouseCapturing || mouseCapturingMod) && idx > 0 && idx < nMouseActions && nCode == HC_ACTION) {
        MSLLHOOKSTRUCT* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lp);

        if (!(ms->flags & LLMHF_INJECTED)) {
            playMouseSound();
            if(idx == 10) {
                if(keyIconStyle) {
                    swprintf(c, 64, (int)(ms->mouseData) > 0 ? L"⤒" : L"⤓");
                } else {
                    swprintf(c, 64, (int)(ms->mouseData) > 0 ? T(L"%s上") : T(L"%s下"), T(mouseActions[idx]));
                }
            } else if(mergeMouseActions) {
                switch (idx) {
                    case 1:
                    case 4:
                    case 7:
                        swprintf(c, 64, getMouseActionLabel(idx));
                        mouseButtonDown = GetTickCount();
                        if(lastClick > 0 && (GetTickCount() - lastClick) <= GetDoubleClickTime()) {
                            behavior = 3;
                            // clear deferred label like LButtonDown/RButtonDown/MButtonDown
                            deferredLabel[0] = '\0';
                        } else {
                            // show it some time later instead of right now
                            behavior = 3;
                        }
                        break;
                    case 2:
                    case 5:
                    case 8:
                        if(GetTickCount() - mouseButtonDown > 200) {
                            swprintf(c, 64, getMouseActionLabel(idx));
                            lastClick = 0;
                        } else {
                            behavior = 2;
                            // clear deferred label like LButtonDown/RButtonDown/MButtonDown
                            deferredLabel[0] = '\0';
                            if(lastClick > 0) {
                                if((GetTickCount() - lastClick) <= GetDoubleClickTime()) {
                                    swprintf(c, 64, getMouseClickLabel((idx-2)/3, TRUE));
                                } else {
                                    swprintf(c, 64, getMouseClickLabel((idx-2)/3, FALSE));
                                }
                                lastClick = 0;
                            } else {
                                lastClick = GetTickCount();
                                swprintf(c, 64, getMouseClickLabel((idx-2)/3, FALSE));
                            }
                        }
                        mouseButtonDown = 0;
                        break;
                    default:
                        swprintf(c, 64, getMouseActionLabel(idx));
                        mouseButtonDown = 0;
                        break;
                }
            } else {
                swprintf(c, 64, getMouseActionLabel(idx));
                if (idx == 1 || idx == 4 || idx == 7) {
                    holdButton = TRUE;
                }
            }

            if(modifierkey[0] != '\0') {
                modifierUsed = TRUE;
                swprintf(tmp, 64, L"%s %c %s", modifierkey, comboChars[1], c);
                if(!keyIconStyle) {
                    addBracket(tmp);
                }
                showText(tmp, behavior);
            } else if(GetKeyState(VK_SHIFT) < 0) {
                swprintf(tmp, 64, L"⇧ Shift %c %s", comboChars[1], c);
                if(!keyIconStyle) {
                    addBracket(tmp);
                }
                showText(tmp, behavior);
            } else if(!mouseCapturingMod) {
                swprintf(tmp, 64, L"%s", c);
                if(!keyIconStyle) {
                    addBracket(tmp);
                }
                showText(tmp, behavior);
            }

            fadeLastLabel(!holdButton);
        }
    }
    return CallNextHookEx(moshook, nCode, wp, lp);
}
