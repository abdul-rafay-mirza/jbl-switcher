// jbl: command-line client plus a background process that holds the BLE connection.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::Advertisement;
using namespace winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;
using winrt::Windows::Security::Cryptography::CryptographicBuffer;

const wchar_t* PIPE = L"\\\\.\\pipe\\jbl";
const winrt::guid WRITE_ID{L"65786365-6c70-6f69-6e74-2e636f6d0002"};
const winrt::guid NOTIFY_ID{L"65786365-6c70-6f69-6e74-2e636f6d0001"};
BluetoothLEDevice g_dev{nullptr};
GattCharacteristic g_write{nullptr}, g_notify{nullptr};
std::atomic<int> g_mode{-1};

struct Found {
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    uint64_t address = 0;
    BluetoothAddressType type{};
    ~Found() { CloseHandle(event); }
};

void disconnect() {
    g_write = nullptr;
    g_notify = nullptr;
    if (g_dev) g_dev.Close();
    g_dev = nullptr;
}

bool connected() {
    return g_write && g_dev.ConnectionStatus() == BluetoothConnectionStatus::Connected;
}

bool connect() {
    disconnect();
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
    if (!g_write || !g_notify) return false;
    g_notify.ValueChanged([](auto&&, GattValueChangedEventArgs const& args) {
        winrt::com_array<uint8_t> d;
        CryptographicBuffer::CopyToByteArray(args.CharacteristicValue(), d);
        if (d.size() >= 10 && d[0] == 0xaa && d[1] == 0x91 && d[3] == 0x12)
            g_mode = d[5] ? 0 : d[7] ? 1 : d[9] ? 2 : -1;
    });
    return g_notify.WriteClientCharacteristicConfigurationDescriptorAsync(
        GattClientCharacteristicConfigurationDescriptorValue::Notify).get()
        == GattCommunicationStatus::Success;
}

void write(const std::vector<uint8_t>& bytes) {
    auto buffer = CryptographicBuffer::CreateFromByteArray(bytes);
    if (g_write.WriteValueAsync(buffer, GattWriteOption::WriteWithResponse).get()
            != GattCommunicationStatus::Success)
        throw winrt::hresult_error(E_FAIL, L"write failed");
}

std::wstring handle(const std::wstring& cmd) {
    if (cmd == L"disconnect") { disconnect(); return L"Disconnected"; }
    if (cmd == L"status" && !connected()) return L"Not connected";
    if (!connected() && !connect()) {
        disconnect();
        return L"Earbuds not found. Open the case and retry.";
    }
    if (cmd == L"nc") write({0xaa, 0x91, 0x07, 0x10, 0x01, 0x01, 0x02, 0x00, 0x03, 0x00});
    if (cmd == L"aa") write({0xaa, 0x91, 0x07, 0x10, 0x01, 0x00, 0x02, 0x01, 0x03, 0x00});
    if (cmd == L"tt") write({0xaa, 0x91, 0x07, 0x10, 0x01, 0x00, 0x02, 0x00, 0x03, 0x01});
    if (cmd == L"off") write({0xaa, 0x91, 0x07, 0x10, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00});
    Sleep(300);
    write({0xaa, 0x91, 0x01, 0x11});
    Sleep(500);
    const wchar_t* names[] = {L"Off", L"ANC", L"Ambient", L"TalkThru"};
    return std::wstring(L"Connected. Mode: ") + names[g_mode + 1];
}

int daemon() {
    winrt::init_apartment();
    HANDLE pipe = CreateNamedPipeW(PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS,
        1, 512, 512, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return 1;  // already running
    for (bool running = true; running;) {
        if (!ConnectNamedPipe(pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
            DisconnectNamedPipe(pipe);
            continue;
        }
        wchar_t in[64]{};
        DWORD n = 0;
        if (ReadFile(pipe, in, sizeof(in) - sizeof(wchar_t), &n, nullptr)) {
            std::wstring cmd = in, reply;
            try { reply = handle(cmd); }
            catch (winrt::hresult_error const& e) {
                disconnect();
                reply = L"Failed: " + std::wstring(e.message());
            }
            WriteFile(pipe, reply.c_str(), static_cast<DWORD>((reply.size() + 1) * 2), &n, nullptr);
            FlushFileBuffers(pipe);
            running = cmd != L"disconnect" && g_write;  // don't linger without a connection
        }
        DisconnectNamedPipe(pipe);
    }
    disconnect();
    return 0;
}

bool request(const std::wstring& cmd, std::wstring& reply) {
    wchar_t out[256]{};
    DWORD n = 0;
    if (!CallNamedPipeW(PIPE, (void*)cmd.c_str(), static_cast<DWORD>((cmd.size() + 1) * 2),
                        out, sizeof(out) - sizeof(wchar_t), &n, 30000)) return false;
    reply = out;
    return true;
}

void startDaemon() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(exe) + L"\" --daemon";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS,
                       nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    for (int i = 0; i < 50 && !WaitNamedPipeW(PIPE, 100); ++i) Sleep(100);
}

int wmain(int argc, wchar_t** argv) {
    std::wstring cmd = argc == 2 ? argv[1] : L"";
    if (cmd == L"--daemon") return daemon();
    bool starts = cmd == L"connect" || cmd == L"nc" || cmd == L"aa" || cmd == L"tt" || cmd == L"off";
    if (!starts && cmd != L"status" && cmd != L"disconnect") {
        puts("Usage: jbl <command>\n\n"
             "  connect     search and connect\n"
             "  status      connection and current mode\n"
             "  nc          noise cancelling\n"
             "  aa          Ambient Aware\n"
             "  tt          TalkThru\n"
             "  off         Ambient Sound Control off\n"
             "  disconnect  disconnect and stop the background process\n"
             "  --help      show this help");
        return cmd == L"--help" ? 0 : 1;
    }
    std::wstring reply;
    if (!request(cmd, reply)) {
        if (!starts) { puts("Not connected"); return 0; }
        startDaemon();
        if (!request(cmd, reply)) { puts("Could not reach the background process"); return 1; }
    }
    wprintf(L"%ls\n", reply.c_str());
    return reply.rfind(L"Connected", 0) == 0 || reply == L"Disconnected" || cmd == L"status" ? 0 : 1;
}
