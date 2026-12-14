#pragma once
#include <Windows.h>

inline bool MenuConsumesKeyboardMessage(UINT message, WPARAM key)
{
    // The game may have seen the press before the overlay opened. Always
    // forward releases, and let the game track modifier presses as well.
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) {
        switch (key) {
        case VK_MENU: case VK_LMENU: case VK_RMENU:
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
        case VK_LWIN: case VK_RWIN:
            return false;
        default:
            return true;
        }
    }
    return message == WM_CHAR || message == WM_SYSCHAR ||
           message == WM_DEADCHAR || message == WM_SYSDEADCHAR || message == WM_UNICHAR;
}
