// SPDX-License-Identifier: Apache-2.0
// From a key message of Windows to the words with which a web page knows that key.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <string>

namespace scarlett::nui {

/// The place of the key on the keyboard, whatever is written on it.
inline std::string CodeOf(uint32_t scan, bool extended) {
    if (extended) {
        switch (scan) {
            case 0x1C: return "NumpadEnter"; case 0x1D: return "ControlRight"; case 0x35: return "NumpadDivide"; case 0x37: return "PrintScreen"; case 0x38: return "AltRight";
            case 0x45: return "NumLock"; case 0x47: return "Home"; case 0x48: return "ArrowUp"; case 0x49: return "PageUp"; case 0x4B: return "ArrowLeft"; case 0x4D: return "ArrowRight";
            case 0x4F: return "End"; case 0x50: return "ArrowDown"; case 0x51: return "PageDown"; case 0x52: return "Insert"; case 0x53: return "Delete";
            case 0x5B: return "MetaLeft"; case 0x5C: return "MetaRight"; case 0x5D: return "ContextMenu"; default: return "";
        }
    }
    static const char* const names[] = {
        "", "Escape", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "Digit0", "Minus", "Equal", "Backspace", "Tab",
        "KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyO", "KeyP", "BracketLeft", "BracketRight", "Enter", "ControlLeft", "KeyA", "KeyS",
        "KeyD", "KeyF", "KeyG", "KeyH", "KeyJ", "KeyK", "KeyL", "Semicolon", "Quote", "Backquote", "ShiftLeft", "Backslash", "KeyZ", "KeyX", "KeyC", "KeyV",
        "KeyB", "KeyN", "KeyM", "Comma", "Period", "Slash", "ShiftRight", "NumpadMultiply", "AltLeft", "Space", "CapsLock", "F1", "F2", "F3", "F4", "F5",
        "F6", "F7", "F8", "F9", "F10", "Pause", "ScrollLock", "Numpad7", "Numpad8", "Numpad9", "NumpadSubtract", "Numpad4", "Numpad5", "Numpad6", "NumpadAdd", "Numpad1",
        "Numpad2", "Numpad3", "Numpad0", "NumpadDecimal", "", "", "IntlBackslash", "F11", "F12"};
    return scan < std::size(names) ? names[scan] : "";
}

inline std::string Utf8(const wchar_t* s, int n) {
    std::string out(size_t(n) * 3 + 1, '\0');
    out.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, s, n, out.data(), int(out.size()), nullptr, nullptr)));
    return out;
}
inline std::string Utf8(const std::wstring& s) { return Utf8(s.data(), int(s.size())); }
inline std::wstring Wide(const std::string& s) {
    std::wstring out(s.size() + 1, L'\0');
    out.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()))));
    return out;
}

/// What the key means: a letter with its shift, or the name of the key.
inline std::string KeyOf(uint32_t vk, uint32_t scan, uint32_t modifiers) {
    switch (vk) {
        case VK_BACK: return "Backspace"; case VK_TAB: return "Tab"; case VK_RETURN: return "Enter"; case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return "Shift";
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return "Control"; case VK_MENU: case VK_LMENU: case VK_RMENU: return "Alt"; case VK_PAUSE: return "Pause"; case VK_CAPITAL: return "CapsLock";
        case VK_ESCAPE: return "Escape"; case VK_SPACE: return " "; case VK_PRIOR: return "PageUp"; case VK_NEXT: return "PageDown"; case VK_END: return "End"; case VK_HOME: return "Home";
        case VK_LEFT: return "ArrowLeft"; case VK_UP: return "ArrowUp"; case VK_RIGHT: return "ArrowRight"; case VK_DOWN: return "ArrowDown"; case VK_SNAPSHOT: return "PrintScreen";
        case VK_INSERT: return "Insert"; case VK_DELETE: return "Delete"; case VK_LWIN: case VK_RWIN: return "Meta"; case VK_APPS: return "ContextMenu"; case VK_NUMLOCK: return "NumLock"; case VK_SCROLL: return "ScrollLock";
        default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    BYTE state[256] = {};
    if (modifiers & 1) state[VK_SHIFT] = 0x80;
    if (modifiers & 8) state[VK_CAPITAL] = 1;
    if ((modifiers & 6) == 6) state[VK_CONTROL] = state[VK_MENU] = 0x80;  // AltGr
    wchar_t text[8] = {};
    const int n = ToUnicodeEx(vk, scan, state, text, 8, 1u << 2, GetKeyboardLayout(0));  // without touching the accents that are waiting
    return n > 0 && text[0] >= 32 ? Utf8(text, n) : n < 0 ? "Dead" : "Unidentified";
}

inline std::string Quoted(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (uint8_t(c) < 32) { char t[8]; std::snprintf(t, sizeof(t), "\\u%04x", unsigned(uint8_t(c))); out += t; }
        else out += c;
    }
    return out + "\"";
}

/// The parameters of Input.dispatchKeyEvent. Empty when the message does not say anything to a page.
inline std::string KeyEvent(uint32_t message, uint64_t wParam, uint64_t lParam, uint32_t modifiers) {
    const uint32_t cdp = (modifiers & 4 ? 1u : 0u) | (modifiers & 2 ? 2u : 0u) | (modifiers & 1 ? 8u : 0u);
    if (message == WM_CHAR || message == WM_SYSCHAR) {
        const wchar_t c = wchar_t(wParam);
        if (message == WM_SYSCHAR || (c < 32 && c != L'\r')) return "";
        const std::string text = Quoted(Utf8(&c, 1));
        return "{\"type\":\"char\",\"modifiers\":" + std::to_string(cdp & 8) + ",\"text\":" + text + ",\"unmodifiedText\":" + text + "}";
    }
    const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    if (!down && message != WM_KEYUP && message != WM_SYSKEYUP) return "";
    const uint32_t vk = uint32_t(wParam), scan = uint32_t(lParam >> 16) & 0xFF;
    const bool extended = (lParam >> 24 & 1) != 0;
    std::string out = std::string("{\"type\":\"") + (down ? "rawKeyDown" : "keyUp") + "\",\"modifiers\":" + std::to_string(cdp);
    out += ",\"windowsVirtualKeyCode\":" + std::to_string(vk) + ",\"nativeVirtualKeyCode\":" + std::to_string(vk);
    out += ",\"code\":" + Quoted(CodeOf(scan, extended)) + ",\"key\":" + Quoted(KeyOf(vk, scan, modifiers));
    if (down && (lParam >> 30 & 1) != 0) out += ",\"autoRepeat\":true";
    const bool pad = (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) || (extended && vk == VK_RETURN);
    if (pad) out += ",\"isKeypad\":true,\"location\":3";
    return out + "}";
}

}  // namespace scarlett::nui
