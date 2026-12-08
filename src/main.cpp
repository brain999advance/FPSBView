#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {
constexpr wchar_t kClassName[] = L"FPSBViewOverlay";
struct Settings {
    int x = 20, y = 20, textSize = 24, alpha = 235, updateMs = 100;
    bool extended = true, clickThrough = true;
    UINT toggleKey = VK_F8, settingsKey = VK_F9, exitKey = VK_F10;
};
struct FrameStats {
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    std::vector<double> times;
    double current = 0, average = 0, minimum = 0, frameMs = 0;
    void Tick() {
        const auto now = std::chrono::steady_clock::now();
        frameMs = std::clamp(std::chrono::duration<double, std::milli>(now - last).count(), 0.1, 1000.0);
        last = now; current = 1000.0 / frameMs; times.push_back(frameMs);
        if (times.size() > 120) times.erase(times.begin());
        double sum = 0, slowest = 1000000.0;
        for (double t : times) { sum += t; slowest = std::min(slowest, 1000.0 / t); }
        average = 1000.0 / (sum / times.size()); minimum = slowest;
    }
};
Settings settings;
FrameStats stats;
bool visible = true, settingsMode = false;
POINT dragStart{}, windowStart{};
std::chrono::steady_clock::time_point lastDisplay = std::chrono::steady_clock::now();

std::wstring ConfigPath() {
    wchar_t path[MAX_PATH]{}; GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring result(path); const auto slash = result.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"config.ini" : result.substr(0, slash + 1) + L"config.ini";
}
void LoadConfig() {
    std::ifstream file(ConfigPath()); std::string line;
    while (std::getline(file, line)) {
        const auto separator = line.find('='); if (separator == std::string::npos) continue;
        const auto key = line.substr(0, separator); const int value = std::atoi(line.substr(separator + 1).c_str());
        if (key == "x") settings.x = value; else if (key == "y") settings.y = value;
        else if (key == "text_size") settings.textSize = value; else if (key == "alpha") settings.alpha = value;
        else if (key == "update_ms") settings.updateMs = value; else if (key == "extended") settings.extended = value != 0;
        else if (key == "click_through") settings.clickThrough = value != 0;
        else if (key == "hotkey_toggle") settings.toggleKey = static_cast<UINT>(value);
        else if (key == "hotkey_settings") settings.settingsKey = static_cast<UINT>(value);
        else if (key == "hotkey_exit") settings.exitKey = static_cast<UINT>(value);
    }
    settings.textSize = std::clamp(settings.textSize, 12, 72);
    settings.alpha = std::clamp(settings.alpha, 40, 255);
    settings.updateMs = std::clamp(settings.updateMs, 30, 1000);
}
void SaveConfig() {
    std::ofstream file(ConfigPath(), std::ios::trunc);
    file << "# FPS BView settings\n" << "x=" << settings.x << '\n' << "y=" << settings.y << '\n'
         << "text_size=" << settings.textSize << '\n' << "alpha=" << settings.alpha << '\n'
         << "update_ms=" << settings.updateMs << '\n' << "extended=" << (settings.extended ? 1 : 0) << '\n'
         << "click_through=" << (settings.clickThrough ? 1 : 0) << '\n'
         << "hotkey_toggle=" << settings.toggleKey << '\n' << "hotkey_settings=" << settings.settingsKey << '\n';
    file << "hotkey_exit=" << settings.exitKey << '\n';
}
void SetClickThrough(HWND window, bool enabled) {
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    style = enabled ? style | WS_EX_TRANSPARENT : style & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
    SetWindowLongPtrW(window, GWL_EXSTYLE, style);
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
std::wstring OverlayText() {
    std::wostringstream text; text.setf(std::ios::fixed); text.precision(0); text << L"FPS: " << stats.current;
    if (settings.extended) { text << L"\nAVG: " << stats.average << L"\nMIN: " << stats.minimum; text.precision(1); text << L"\nFrame time: " << stats.frameMs << L" ms"; }
    if (settingsMode) text << L"\n[SETTINGS]  Arrows: move  F9: close";
    return text.str();
}
void Paint(HWND window, HDC dc) {
    RECT client{}; GetClientRect(window, &client); HBRUSH bg = CreateSolidBrush(RGB(18, 22, 30)); FillRect(dc, &client, bg); DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(110, 230, 170));
    HFONT font = CreateFontW(-settings.textSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FF_DONTCARE, L"Segoe UI");
    HFONT old = static_cast<HFONT>(SelectObject(dc, font)); RECT area{10, 8, client.right - 10, client.bottom - 8};
    DrawTextW(dc, OverlayText().c_str(), -1, &area, DT_LEFT | DT_TOP | DT_NOCLIP); SelectObject(dc, old); DeleteObject(font);
}
void MoveOverlay(HWND window, int dx, int dy) {
    RECT rect{}; GetWindowRect(window, &rect); settings.x = rect.left + dx; settings.y = rect.top + dy;
    SetWindowPos(window, HWND_TOPMOST, settings.x, settings.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: SetLayeredWindowAttributes(window, 0, static_cast<BYTE>(settings.alpha), LWA_ALPHA); SetTimer(window, 1, 16, nullptr); return 0;
    case WM_TIMER:
        stats.Tick();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - lastDisplay).count() >= settings.updateMs) {
            lastDisplay = std::chrono::steady_clock::now();
            InvalidateRect(window, nullptr, TRUE);
        }
        return 0;
    case WM_HOTKEY:
        if (wParam == 1) { visible = !visible; ShowWindow(window, visible ? SW_SHOWNOACTIVATE : SW_HIDE); }
        else if (wParam == 2) {
            settingsMode = !settingsMode;
            SetClickThrough(window, !settingsMode && settings.clickThrough);
            if (settingsMode) { SetForegroundWindow(window); SetFocus(window); }
            InvalidateRect(window, nullptr, TRUE);
        } else if (wParam == 3) {
            DestroyWindow(window);
        }
        return 0;
    case WM_KEYDOWN:
        if (settingsMode) { if (wParam == VK_LEFT) MoveOverlay(window, -5, 0); if (wParam == VK_RIGHT) MoveOverlay(window, 5, 0); if (wParam == VK_UP) MoveOverlay(window, 0, -5); if (wParam == VK_DOWN) MoveOverlay(window, 0, 5); }
        return 0;
    case WM_LBUTTONDOWN:
        if (settingsMode) { dragStart = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT rect{}; GetWindowRect(window, &rect); windowStart = {rect.left, rect.top}; SetCapture(window); } return 0;
    case WM_MOUSEMOVE:
        if (settingsMode && (wParam & MK_LBUTTON)) { settings.x = windowStart.x + GET_X_LPARAM(lParam) - dragStart.x; settings.y = windowStart.y + GET_Y_LPARAM(lParam) - dragStart.y; SetWindowPos(window, HWND_TOPMOST, settings.x, settings.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); } return 0;
    case WM_LBUTTONUP: ReleaseCapture(); return 0;
    case WM_NCHITTEST: return (!settingsMode && settings.clickThrough) ? HTTRANSPARENT : HTCLIENT;
    case WM_PAINT: { PAINTSTRUCT paint{}; HDC dc = BeginPaint(window, &paint); Paint(window, dc); EndPaint(window, &paint); return 0; }
    case WM_DESTROY: KillTimer(window, 1); UnregisterHotKey(window, 1); UnregisterHotKey(window, 2); UnregisterHotKey(window, 3); SaveConfig(); PostQuitMessage(0); return 0;
    default: return DefWindowProcW(window, message, wParam, lParam);
    }
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    LoadConfig(); WNDCLASSW cls{}; cls.hInstance = instance; cls.lpfnWndProc = WindowProc; cls.lpszClassName = kClassName; cls.hCursor = LoadCursorW(nullptr, IDC_ARROW); cls.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    if (!RegisterClassW(&cls)) return 1;
    const DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | (settings.clickThrough ? WS_EX_TRANSPARENT : 0);
    HWND window = CreateWindowExW(ex, kClassName, L"FPS BView", WS_POPUP, settings.x, settings.y, 280, settings.extended ? 145 : 65, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    RegisterHotKey(window, 1, MOD_NOREPEAT, settings.toggleKey);
    RegisterHotKey(window, 2, MOD_NOREPEAT, settings.settingsKey);
    RegisterHotKey(window, 3, MOD_NOREPEAT, settings.exitKey);
    ShowWindow(window, SW_SHOWNOACTIVATE); UpdateWindow(window);
    MSG message{}; while (GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); } return static_cast<int>(message.wParam);
}
