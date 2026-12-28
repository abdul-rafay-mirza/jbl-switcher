// JBL Tune 255NC switcher: Win32 + GDI+ for the UI, C++/WinRT for BLE. Build with MSVC.
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <objidl.h>
#include <algorithm>
using std::min; using std::max;
#include <gdiplus.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::Advertisement;
using namespace winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;
using winrt::Windows::Security::Cryptography::CryptographicBuffer;
namespace gp = Gdiplus;

// ---------- Bluetooth (worker thread) ----------
const winrt::guid WRITE_ID{L"65786365-6c70-6f69-6e74-2e636f6d0002"};
const winrt::guid NOTIFY_ID{L"65786365-6c70-6f69-6e74-2e636f6d0001"};
const std::vector<uint8_t> STATUS_CMD{0xaa, 0x91, 0x01, 0x11};
const std::vector<uint8_t> MODE_CMD[4] = {
    {0xaa, 0x91, 0x07, 0x10, 0x01, 0x01, 0x02, 0x00, 0x03, 0x00},
    {0xaa, 0x91, 0x07, 0x10, 0x01, 0x00, 0x02, 0x01, 0x03, 0x00},
    {0xaa, 0x91, 0x07, 0x10, 0x01, 0x00, 0x02, 0x00, 0x03, 0x01},
    {0xaa, 0x91, 0x07, 0x10, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00}};  // all off
const wchar_t* NAMES[4] = {L"ANC", L"Ambient", L"TalkThru", L"Off"};

constexpr UINT WM_STATUS = WM_APP + 1, WM_MODE = WM_APP + 2, WM_DONE = WM_APP + 3;
HWND g_hwnd;
BluetoothLEDevice g_dev{nullptr};
GattCharacteristic g_write{nullptr}, g_notify{nullptr};

void setStatus(std::wstring s) {
    PostMessageW(g_hwnd, WM_STATUS, 0, reinterpret_cast<LPARAM>(new std::wstring(std::move(s))));
}

void disconnect() {
    g_write = nullptr;
    g_notify = nullptr;
    if (g_dev) g_dev.Close();
    g_dev = nullptr;
}

void onNotify(GattCharacteristic const&, GattValueChangedEventArgs const& args) {
    winrt::com_array<uint8_t> d;
    CryptographicBuffer::CopyToByteArray(args.CharacteristicValue(), d);
    if (d.size() >= 10 && d[0] == 0xaa && d[1] == 0x91 && d[3] == 0x12) {
        int mode = d[5] ? 0 : d[7] ? 1 : d[9] ? 2 : 3;
        PostMessageW(g_hwnd, WM_MODE, static_cast<WPARAM>(mode), 0);
        setStatus(NAMES[mode]);
    }
}

struct Found {
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    uint64_t address = 0;
    BluetoothAddressType type{};
    ~Found() { CloseHandle(event); }
};

bool connect() {
    setStatus(L"Searching…");
    auto found = std::make_shared<Found>();
    BluetoothLEAdvertisementWatcher watcher;
    watcher.ScanningMode(BluetoothLEScanningMode::Active);
    watcher.Received([found](auto&&, BluetoothLEAdvertisementReceivedEventArgs const& a) {
        std::wstring name{a.Advertisement().LocalName()};
        if (name.find(L"255NC") == std::wstring::npos) return;
        found->address = a.BluetoothAddress();
        found->type = a.BluetoothAddressType();
        SetEvent(found->event);
    });
    watcher.Start();
    DWORD wait = WaitForSingleObject(found->event, 15000);
    watcher.Stop();
    if (wait != WAIT_OBJECT_0) return false;

    g_dev = BluetoothLEDevice::FromBluetoothAddressAsync(found->address, found->type).get();
    if (!g_dev) return false;
    for (auto service : g_dev.GetGattServicesAsync(BluetoothCacheMode::Uncached).get().Services()) {
        auto result = service.GetCharacteristicsAsync().get();
        if (result.Status() != GattCommunicationStatus::Success) continue;
        for (auto c : result.Characteristics()) {
            if (c.Uuid() == WRITE_ID) g_write = c;
            if (c.Uuid() == NOTIFY_ID) g_notify = c;
        }
    }
    if (!g_write || !g_notify) throw winrt::hresult_error(E_FAIL, L"JBL characteristics not found");

    g_notify.ValueChanged(onNotify);
    auto status = g_notify.WriteClientCharacteristicConfigurationDescriptorAsync(
        GattClientCharacteristicConfigurationDescriptorValue::Notify).get();
    if (status != GattCommunicationStatus::Success)
        throw winrt::hresult_error(E_FAIL, L"could not enable notifications");
    return true;
}

void write(const std::vector<uint8_t>& bytes) {
    auto buffer = CryptographicBuffer::CreateFromByteArray(bytes);
    if (g_write.WriteValueAsync(buffer, GattWriteOption::WriteWithResponse).get()
            != GattCommunicationStatus::Success)
        throw winrt::hresult_error(E_FAIL, L"write failed");
}

void sendCommand(int command) {  // -1 = just read the status
    // If the jbl background process is running, it owns the connection: go through it.
    const wchar_t* words[] = {L"status", L"nc", L"aa", L"tt", L"off"};
    const wchar_t* word = words[command + 1];
    wchar_t reply[256]{};
    DWORD n = 0;
    if (CallNamedPipeW(L"\\\\.\\pipe\\jbl", (void*)word, static_cast<DWORD>((wcslen(word) + 1) * 2),
                       reply, sizeof(reply) - sizeof(wchar_t), &n, 30000)) {
        disconnect();
        std::wstring r = reply;
        size_t at = r.find(L"Mode: ");
        if (at != std::wstring::npos) {
            r = r.substr(at + 6);
            int mode = -1;
            for (int i = 0; i < 4; ++i)
                if (r == NAMES[i]) mode = i;
            PostMessageW(g_hwnd, WM_MODE, static_cast<WPARAM>(mode), 0);
        }
        setStatus(r);
        PostMessageW(g_hwnd, WM_DONE, 0, 0);
        return;
    }
    winrt::init_apartment();
    try {
        if (g_dev && g_dev.ConnectionStatus() == BluetoothConnectionStatus::Disconnected) disconnect();
        if (!g_write && !connect()) {
            disconnect();
            setStatus(L"Not found. Open the case and retry.");
        } else {
            setStatus(L"Switching…");
            if (command >= 0) write(MODE_CMD[command]);
            Sleep(300);
            write(STATUS_CMD);
        }
    } catch (winrt::hresult_error const& e) {
        disconnect();
        setStatus(L"Failed: " + std::wstring(e.message()));
    }
    PostMessageW(g_hwnd, WM_DONE, 0, 0);
}

// ---------- UI ----------
std::wstring g_status = L"Ready";
int g_mode = -1, g_hover = -1;
bool g_busy = false;
float g_scale = 1;
gp::Image *g_photo, *g_avatar;
gp::RectF g_hit[6];  // 0-3 mode tiles, 4 refresh, 5 fullscreen

void press(int command) {
    if (g_busy) return;
    g_busy = true;
    std::thread(sendCommand, command).detach();
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

gp::Color rgb(unsigned hex, BYTE a = 255) {
    return gp::Color(a, (hex >> 16) & 255, (hex >> 8) & 255, hex & 255);
}

void roundRect(gp::GraphicsPath& p, gp::RectF r, float rad) {
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
}

// Icons use the same 24x24 coordinates as the SVGs. id: 0-3 modes, 4 refresh, 5 fullscreen
void icon(gp::Graphics& g, int id, float x, float y, float size, BYTE a) {
    auto saved = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(size / 24, size / 24);
    gp::Pen p(rgb(0xe8eaf0, a), 1.8f);
    p.SetLineCap(gp::LineCapRound, gp::LineCapRound, gp::DashCapRound);
    p.SetLineJoin(gp::LineJoinRound);
    auto lines = [&](std::initializer_list<gp::PointF> pts) {
        g.DrawLines(&p, pts.begin(), static_cast<INT>(pts.size()));
    };
    if (id == 0) {
        lines({{2, 12}, {5, 12}, {7, 6}, {10, 18}, {12, 12}, {22, 12}});
        lines({{15, 8}, {21, 16}});
        lines({{21, 8}, {15, 16}});
    } else if (id == 1) {
        g.DrawEllipse(&p, 9.5f, 9.5f, 5.0f, 5.0f);
        for (float r : {6.4f, 10.6f}) {
            g.DrawArc(&p, 12 - r, 12 - r, 2 * r, 2 * r, 135, 90);
            g.DrawArc(&p, 12 - r, 12 - r, 2 * r, 2 * r, -45, 90);
        }
    } else if (id == 2) {
        lines({{4, 5}, {20, 5}, {20, 16}, {10, 16}, {5, 20}, {5, 16}, {4, 16}, {4, 5}});
        for (float cx : {8.0f, 12.0f, 16.0f}) lines({{cx, 10.5f}, {cx + .01f, 10.5f}});
    } else if (id == 3) {
        lines({{12, 3}, {12, 12}});
        g.DrawArc(&p, 4.0f, 4.0f, 16.0f, 16.0f, -51, 282);
    } else if (id == 4) {
        g.DrawArc(&p, 4.0f, 3.0f, 16.0f, 16.0f, 0, -323);
        lines({{20, 4}, {20, 11}, {13, 11}});
    } else {
        lines({{4, 9}, {4, 4}, {9, 4}});
        lines({{15, 4}, {20, 4}, {20, 9}});
        lines({{20, 15}, {20, 20}, {15, 20}});
        lines({{9, 20}, {4, 20}, {4, 15}});
    }
    g.Restore(saved);
}

void text(gp::Graphics& g, const std::wstring& s, gp::RectF r, float px, unsigned color,
          bool centered = true, bool bold = false, BYTE a = 255) {
    gp::Font font(L"Segoe UI", px, bold ? gp::FontStyleBold : gp::FontStyleRegular, gp::UnitPixel);
    gp::SolidBrush brush(rgb(color, a));
    gp::StringFormat f;
    f.SetAlignment(centered ? gp::StringAlignmentCenter : gp::StringAlignmentNear);
    f.SetLineAlignment(gp::StringAlignmentCenter);
    g.DrawString(s.c_str(), -1, &font, r, &f, &brush);
}

void draw(gp::Graphics& g, float w, float h) {
    g.Clear(rgb(0x15171c));
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);

    // Header
    if (g_avatar->GetLastStatus() == gp::Ok) {
        gp::TextureBrush tb(g_avatar);
        tb.TranslateTransform(16, 18);
        tb.ScaleTransform(34.0f / g_avatar->GetWidth(), 34.0f / g_avatar->GetHeight());
        g.FillEllipse(&tb, 16, 18, 34, 34);
    }
    text(g, L"Tune 255NC", {56, 16, 200, 38}, 18, 0xe8eaf0, false, true);
    for (int i = 4; i < 6; ++i) {
        g_hit[i] = {w - 16 - 38 - (5 - i) * 44.0f, 16, 38, 38};
        gp::SolidBrush bg(rgb(0x20232b));
        g.FillEllipse(&bg, g_hit[i]);
        if (g_hover == i) {
            gp::Pen border(rgb(0x5a6172), 2);
            g.DrawEllipse(&border, g_hit[i]);
        }
        icon(g, i, g_hit[i].X + 10, g_hit[i].Y + 10, 18, i == 4 && g_busy ? 100 : 255);
    }

    // Photo, fitted into the space between header and tiles
    float top = 66, bottom = h - 16 - 24 - 12 - 122 - 12;
    if (g_photo->GetLastStatus() == gp::Ok) {
        float iw = (float)g_photo->GetWidth(), ih = (float)g_photo->GetHeight();
        float s = min(min(w - 32, 420.0f) / iw, min(bottom - top, 300.0f) / ih);
        g.DrawImage(g_photo, (w - iw * s) / 2, (top + bottom - ih * s) / 2, iw * s, ih * s);
    }

    // Mode tiles
    BYTE a = g_busy ? 150 : 255;
    for (int i = 0; i < 4; ++i) {
        gp::RectF r((w - 402) / 2 + (i % 2) * 206.0f, bottom + 12 + (i / 2) * 66.0f, 196, 56);
        g_hit[i] = r;
        bool active = g_mode == i;
        gp::GraphicsPath path;
        roundRect(path, r, 16);
        gp::SolidBrush bg(rgb(active ? 0x33241b : 0x20232b, a));
        g.FillPath(&bg, &path);
        if (active || (g_hover == i && !g_busy)) {
            gp::Pen border(rgb(active ? 0xff7a29 : 0x5a6172, a), 2);
            g.DrawPath(&border, &path);
        }
        // icon and label side by side, centred as a pair
        gp::Font font(L"Segoe UI", 13, gp::FontStyleRegular, gp::UnitPixel);
        gp::RectF size;
        g.MeasureString(NAMES[i], -1, &font, gp::PointF(0, 0), &size);
        float x = r.X + (r.Width - (28 + 10 + size.Width)) / 2;
        icon(g, i, x, r.Y + 14, 28, a);
        text(g, NAMES[i], {x + 38, r.Y, size.Width + 4, r.Height}, 13, active ? 0xff9a5c : 0xe8eaf0, false, false, a);
    }
    text(g, g_status, {16, h - 40, w - 32, 24}, 13, 0x9aa1b1);
}

void toggleFullscreen(bool allowEnter) {
    static WINDOWPLACEMENT prev{sizeof(prev)};
    static bool full = false;
    if (!full && !allowEnter) return;
    full = !full;
    SetWindowLongW(g_hwnd, GWL_STYLE, WS_VISIBLE | (full ? WS_POPUP : WS_OVERLAPPEDWINDOW));
    if (full) {
        GetWindowPlacement(g_hwnd, &prev);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        RECT r = mi.rcMonitor;
        SetWindowPos(g_hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
    } else {
        SetWindowPlacement(g_hwnd, &prev);
        SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
}

int hitTest(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / g_scale, y = GET_Y_LPARAM(lp) / g_scale;
    for (int i = 0; i < 6; ++i)
        if (g_hit[i].Contains(x, y)) return i;
    return -1;
}

SIZE windowSize(int w, int h) {
    UINT dpi = static_cast<UINT>(96 * g_scale);
    RECT r{0, 0, static_cast<LONG>(w * g_scale), static_cast<LONG>(h * g_scale)};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    return {r.right - r.left, r.bottom - r.top};
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (rc.right > 0 && rc.bottom > 0) {
            gp::Bitmap buffer(rc.right, rc.bottom);  // double buffer: no flicker
            gp::Graphics g(&buffer);
            g.ScaleTransform(g_scale, g_scale);
            draw(g, rc.right / g_scale, rc.bottom / g_scale);
            gp::Graphics(hdc).DrawImage(&buffer, 0, 0, rc.right, rc.bottom);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: break;
    case WM_GETMINMAXINFO: {
        SIZE s = windowSize(440, 380);
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {s.cx, s.cy};
        return 0;
    }
    case WM_DPICHANGED: {
        g_scale = HIWORD(wp) / 96.0f;
        RECT* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
        g_hover = hitTest(lp);
        break;
    }
    case WM_MOUSELEAVE: g_hover = -1; break;
    case WM_LBUTTONUP: {
        int i = hitTest(lp);
        if (i == 5) toggleFullscreen(true);
        else if (i >= 0) press(i == 4 ? -1 : i);
        break;
    }
    case WM_KEYDOWN:
        if (wp == VK_F11) toggleFullscreen(true);
        else if (wp == VK_ESCAPE) toggleFullscreen(false);
        else if (wp >= '1' && wp <= '4') press(static_cast<int>(wp - '1'));
        else if (wp == 'R') press(-1);
        break;
    case WM_STATUS: {
        std::unique_ptr<std::wstring> s(reinterpret_cast<std::wstring*>(lp));
        g_status = *s;
        break;
    }
    case WM_MODE: g_mode = static_cast<int>(wp); break;
    case WM_DONE: g_busy = false; break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Looks next to the exe, then one folder up (so out\main.exe finds the images).
gp::Image* loadImage(const std::wstring& name) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir.erase(dir.find_last_of(L'\\') + 1);
    std::wstring path = dir + name;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) path = dir + L"..\\" + name;
    return new gp::Image(path.c_str());
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    gp::GdiplusStartupInput input;
    ULONG_PTR token;
    gp::GdiplusStartup(&token, &input, nullptr);
    g_photo = loadImage(L"earbuds.png");
    g_avatar = loadImage(L"icon.png");

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"JblSwitcher";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    static_cast<gp::Bitmap*>(g_avatar)->GetHICON(&wc.hIcon);
    RegisterClassW(&wc);

    g_scale = GetDpiForSystem() / 96.0f;
    SIZE s = windowSize(460, 430);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"JBL 255NC", WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, s.cx, s.cy, nullptr, nullptr, inst, nullptr);
    BOOL dark = TRUE;  // dark title bar
    DwmSetWindowAttribute(g_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    COLORREF caption = RGB(0x15, 0x17, 0x1c);  // match the background (Windows 11)
    DwmSetWindowAttribute(g_hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    ShowWindow(g_hwnd, show);
    press(-1);  // search and read the current mode on startup

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    ExitProcess(0);  // don't wait on a Bluetooth thread that may still be scanning
}
