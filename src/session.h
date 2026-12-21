#pragma once
#include "mirror.h"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <thread>
#include <string>

namespace mirra {
constexpr UINT ProjectionStopped = WM_APP + 15;
constexpr UINT ProjectionShown = WM_APP + 16;
constexpr UINT Binding = 97;
constexpr UINT32 DefaultKey = (MOD_CONTROL << 16) | VK_F8;

inline bool modifier(UINT key) {
    return key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU ||
           key == VK_LWIN || key == VK_RWIN || (key >= VK_LSHIFT && key <= VK_RMENU);
}
inline unsigned heldModifiers() {
    auto down = [](int vk) { return (GetKeyState(vk) & 0x8000) != 0; };
    return (down(VK_CONTROL) ? MOD_CONTROL : 0) | (down(VK_MENU) ? MOD_ALT : 0) |
           (down(VK_SHIFT) ? MOD_SHIFT : 0) | (down(VK_LWIN) || down(VK_RWIN) ? MOD_WIN : 0);
}
inline std::wstring keyName(unsigned value) {
    unsigned key = LOWORD(value), mods = HIWORD(value);
    std::wstring label;
    if (mods & MOD_CONTROL) label += L"Ctrl + ";
    if (mods & MOD_ALT)     label += L"Alt + ";
    if (mods & MOD_SHIFT)   label += L"Shift + ";
    if (mods & MOD_WIN)     label += L"Win + ";
    if (!key) return label + L"…";
    if (key >= VK_F1 && key <= VK_F24) return label + L"F" + std::to_wstring(key - VK_F1 + 1);
    if ((key >= L'0' && key <= L'9') || (key >= L'A' && key <= L'Z'))
        return label + wchar_t(key);
    if (key == VK_SPACE) return label + L"Пробел";
    unsigned scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
    LONG param = (scan & 255) << 16;
    if ((scan & 0xff00) == 0xe000) param |= 1 << 24;
    wchar_t result[64]{};
    if (GetKeyNameTextW(param, result, 64)) return label + result;
    return label + L"VK " + std::to_wstring(key);
}
inline bool validKey(unsigned v) {
    unsigned key = LOWORD(v);
    return key >= VK_BACK && key <= 254 && key != VK_ESCAPE && key != VK_F12 &&
           key != VK_PACKET && key != VK_PROCESSKEY && !modifier(key) &&
           (HIWORD(v) & ~15) == 0;
}
struct Shortcut {
    unsigned value = DefaultKey;
    int id = 0;
    static constexpr wchar_t path[] = L"Software\\Mirra";
    void load(HWND w) {
        DWORD number = 0, bytes = sizeof(number);
        if (RegGetValueW(HKEY_CURRENT_USER, path, L"Shortcut", RRF_RT_REG_DWORD,
            nullptr, &number, &bytes) == ERROR_SUCCESS && validKey(number)) value = number;
        bind(w, value);
    }
    // Reserve the new combination first, so a failed assignment keeps the old one.
    bool bind(HWND w, unsigned requested) {
        if (!validKey(requested)) return false;
        if (id && requested == value) return true;
        int nextId = id == Binding ? Binding + 1 : Binding;
        if (!RegisterHotKey(w, nextId, HIWORD(requested) | MOD_NOREPEAT, LOWORD(requested)))
            return false;
        if (id) UnregisterHotKey(w, id);
        id = nextId;
        value = requested;
        return true;
    }
    bool save() const {
        return RegSetKeyValueW(HKEY_CURRENT_USER, path, L"Shortcut", REG_DWORD,
                               &value, sizeof(value)) == ERROR_SUCCESS;
    }
    void release(HWND w) {
        if (id) UnregisterHotKey(w, id);
        id = 0;
    }
};

inline unsigned swipe(POINT start, POINT end, int minLength) {
    int dx = std::abs(int(start.x - end.x)), dy = std::abs(int(start.y - end.y));
    if (dx < minLength && dy < minLength) return 0;
    return dx >= dy ? Horizontal : Vertical;
}
inline RECT normalized(POINT a, POINT b) {
    return RECT{std::min(a.x,b.x),std::min(a.y,b.y),std::max(a.x,b.x),std::max(a.y,b.y)};
}

// The projection owns its own window, immediate context and message queue. Thus
// the picture keeps moving while the main thread is displaying a tray menu.
class Session {
    std::thread worker;
    std::atomic<bool> stopRequested{false};
    std::atomic<unsigned> axes{0};
    int generation = 0;

    HRESULT run(HWND owner, HMONITOR display, RECT screen, RECT region, int serial) {
        HWND overlay = makeProjection(GetModuleHandleW(nullptr), screen, L"Mirra.Projection");
        if (!overlay) return E_ACCESSDENIED;
        HRESULT result = S_OK;
        OffsetRect(&region, -screen.left, -screen.top);
        for (int attempt=0; attempt<3 && !stopRequested; ++attempt) {
            FrameMirror gpu;
            result = gpu.initialize(overlay, display, screen);
            bool shown = false;
            ULONGLONG started = GetTickCount64();
            while (SUCCEEDED(result) && !stopRequested) {
                MSG message;
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    if (message.message == WM_QUIT || message.message == WM_DISPLAYCHANGE) {
                        result = DXGI_ERROR_ACCESS_LOST;
                        break;
                    }
                    DispatchMessageW(&message);
                }
                if (FAILED(result)) break;
                result = gpu.advance(region, axes.load());
                if (!shown && !stopRequested && SUCCEEDED(result)) {
                    if (result != S_FALSE) {
                        SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_SHOWWINDOW |
                            SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
                        shown = true;
                        PostMessageW(owner, ProjectionShown, serial, 0);
                    } else if (GetTickCount64()-started > 2500) result = DXGI_ERROR_WAIT_TIMEOUT;
                }
            }
            ShowWindow(overlay, SW_HIDE);
            if (result != DXGI_ERROR_ACCESS_LOST || stopRequested) break;
            for (int k=0; k<10 && !stopRequested; k++) Sleep(20);
        }
        DestroyWindow(overlay);
        return result;
    }
public:
    RECT area{};
    bool active() const { return worker.joinable(); }
    unsigned flags() const { return axes.load(); }
    void change(unsigned flags) { axes.store(flags); }
    bool current(WPARAM serial) const { return active() && serial == WPARAM(generation); }
    void start(HWND owner, HMONITOR display, RECT screen, RECT selection, unsigned flags) {
        stop();
        stopRequested = false;
        axes = flags;
        area = selection;
        int serial = ++generation;
        worker = std::thread([this,owner,display,screen,selection,serial] {
            HRESULT result = run(owner, display, screen, selection, serial);
            if (!stopRequested) PostMessageW(owner, ProjectionStopped, serial, result);
        });
    }
    void stop() {
        if (!active()) return;
        stopRequested = true;
        worker.join();
        axes = 0;
    }
    ~Session() { stop(); }
};
}
