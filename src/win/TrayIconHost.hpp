#pragma once

#include "../core/Types.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace tpfan {

class TrayIconHost {
public:
    TrayIconHost() = default;
    ~TrayIconHost();

#ifdef _WIN32
    bool Attach(HWND ownerHwnd, HINSTANCE hInstance);
    void Detach();
    void Update(const TelemetrySnapshot& snap, const AppConfig& cfg);
    void ShowContextMenu(HWND ownerHwnd, const TelemetrySnapshot& snap, const AppConfig& cfg);
    void RebuildOnTaskbarRestart();

private:
    HICON CreateDynamicTempIcon(int tempDisplay, TrayColor color, bool fanRunning, bool iconColorFan, UINT dpi);

    HWND ownerHwnd_ = nullptr;
    HINSTANCE hInstance_ = nullptr;
    NOTIFYICONDATAW nid_{};
    HICON currentDynamicIcon_ = nullptr;
    bool attached_ = false;
#endif
};

} // namespace tpfan
