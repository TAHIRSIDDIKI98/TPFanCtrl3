#include "DynamicEcPortTransport.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace tpfan {

namespace {

constexpr uint8_t kEcFlagObf = 0x01;
constexpr uint8_t kEcFlagIbf = 0x02;
constexpr uint8_t kEcCmdRead = 0x80;
constexpr uint8_t kEcCmdWrite = 0x81;

#ifdef _WIN32
// Holds the EC access mutant for the duration of one EC transaction so the ACPI EC driver
// cannot interleave with a raw port handshake.
class EcMutexGuard {
public:
    explicit EcMutexGuard(void* handle) : handle_(static_cast<HANDLE>(handle)) {
        if (handle_) WaitForSingleObject(handle_, 2000);
    }
    ~EcMutexGuard() {
        if (handle_) ReleaseMutex(handle_);
    }
    EcMutexGuard(const EcMutexGuard&) = delete;
    EcMutexGuard& operator=(const EcMutexGuard&) = delete;

private:
    HANDLE handle_ = nullptr;
};
#endif

} // namespace

DynamicEcPortTransport::DynamicEcPortTransport(const ThinkPadModelProfile& profile)
    : profile_(profile), memMap_(GetMemoryMapForProfile(profile)) {
    ecCtrlPort_ = memMap_.cmdPort;
    ecDataPort_ = memMap_.dataPort;
}

DynamicEcPortTransport::~DynamicEcPortTransport() {
    Shutdown();
}

void DynamicEcPortTransport::SetDebugSink(std::function<void(const std::string&)> sink) {
    debugSink_ = std::move(sink);
}

void DynamicEcPortTransport::EmitDebug(const std::string& msg) const {
    if (debugSink_) debugSink_(msg);
}

bool DynamicEcPortTransport::TryInitPawnIO() {
#ifdef _WIN32
    namespace fs = std::filesystem;

    auto tryLoadDll = []() -> HMODULE {
        HMODULE h = LoadLibraryExW(
            L"PawnIOLib.dll", nullptr,
            LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (h) return h;
        wchar_t progFiles[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"ProgramFiles", progFiles, MAX_PATH) > 0) {
            const fs::path candidate = fs::path(progFiles) / L"PawnIO" / L"PawnIOLib.dll";
            if (fs::exists(candidate)) {
                h = LoadLibraryExW(candidate.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
                if (h) return h;
            }
        }
        return LoadLibraryW(L"PawnIOLib.dll");
    };

    HMODULE mod = tryLoadDll();
    if (!mod) {
        EmitDebug("PawnIOLib.dll not found in application directory or %ProgramFiles%\\PawnIO.");
        return false;
    }

    auto openFn = reinterpret_cast<PawnOpenFn>(GetProcAddress(mod, "pawnio_open"));
    auto loadFn = reinterpret_cast<PawnLoadFn>(GetProcAddress(mod, "pawnio_load"));
    auto execFn = reinterpret_cast<PawnExecFn>(GetProcAddress(mod, "pawnio_execute"));
    auto closeFn = reinterpret_cast<PawnCloseFn>(GetProcAddress(mod, "pawnio_close"));
    if (!openFn || !loadFn || !execFn || !closeFn) {
        EmitDebug("PawnIOLib.dll missing expected exports (pawnio_open/load/execute/close).");
        FreeLibrary(mod);
        return false;
    }

    // Service reachability probe only: every module candidate below opens its own executor.
    void* handle = nullptr;
    if (openFn(&handle) < 0 || !handle) {
        EmitDebug("pawnio_open failed (PawnIO kernel service not installed or inaccessible).");
        FreeLibrary(mod);
        return false;
    }
    closeFn(handle);
    handle = nullptr;

    // Locate compiled PawnIO LPC/EC module binary without external SDK headers
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const fs::path exeDir = fs::path(exePath).parent_path();

    std::vector<fs::path> searchDirs = {exeDir, exeDir / L"modules"};
    wchar_t progFiles[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramFiles", progFiles, MAX_PATH) > 0) {
        searchDirs.push_back(fs::path(progFiles) / L"PawnIO");
        searchDirs.push_back(fs::path(progFiles) / L"PawnIO" / L"modules");
    }

    // A module only permits the ports it declares (LpcThinkpadEC: 0x1600..0x161F,
    // LpcACPIEC: 0x62/0x66), so the module and its port pair must be probed together and the
    // pair must return live, non-mirrored telemetry before it is trusted.
    struct ModuleCandidate {
        const wchar_t* file;
        uint16_t cmdPort;
        uint16_t dataPort;
    };
    const ModuleCandidate candidates[] = {
        {L"LpcThinkpadEC.bin", 0x1604, 0x1600},
        {L"LpcACPIEC.bin", 0x66, 0x62},
        {L"LpcIO.bin", 0x1604, 0x1600},
    };

    const char* readCandidates[] = {"ioctl_pio_read", "ioctl_read_port"};
    const char* writeCandidates[] = {"ioctl_pio_write", "ioctl_write_port"};

    bool moduleVerified = false;
    std::string loadedModuleName;
    for (const auto& candidate : candidates) {
        std::vector<uint8_t> blob;
        std::string candidateName;
        for (const auto& dir : searchDirs) {
            const fs::path modPath = dir / candidate.file;
            std::error_code ec;
            if (!fs::exists(modPath, ec)) continue;
            std::ifstream ifs(modPath, std::ios::binary | std::ios::ate);
            if (!ifs) continue;
            const auto sz = ifs.tellg();
            if (sz <= 0) continue;
            blob.resize(static_cast<size_t>(sz));
            ifs.seekg(0);
            if (!ifs.read(reinterpret_cast<char*>(blob.data()), sz)) continue;
            candidateName = modPath.filename().string();
            break;
        }
        if (blob.empty()) continue;

        // A rejected module must not poison the next candidate, so each gets its own executor.
        void* candidateHandle = nullptr;
        if (openFn(&candidateHandle) < 0 || !candidateHandle) {
            EmitDebug("pawnio_open failed while probing " + candidateName + ".");
            continue;
        }
        if (loadFn(candidateHandle, blob.data(), blob.size()) < 0) {
            EmitDebug("PawnIO module " + candidateName + " was rejected by the driver.");
            closeFn(candidateHandle);
            continue;
        }

        ecCtrlPort_ = candidate.cmdPort;
        ecDataPort_ = candidate.dataPort;

        bool ioctlVerified = false;
        for (size_t i = 0; i < 2 && !ioctlVerified; ++i) {
            // Current modules declare ioctl_pio_read(port); older builds take (port, width).
            for (size_t inCount = 1; inCount <= 2 && !ioctlVerified; ++inCount) {
                uint64_t inArgs[2] = {static_cast<uint64_t>(ecCtrlPort_), 1ULL};
                uint64_t outVal[1] = {0xFF};
                size_t retSize = 0;
                if (execFn(candidateHandle, readCandidates[i], inArgs, inCount, outVal, 1, &retSize) >= 0) {
                    pawnReadProc_ = readCandidates[i];
                    pawnWriteProc_ = writeCandidates[i];
                    pawnReadInCount_ = inCount;
                    pawnWriteInCount_ = inCount + 1;
                    ioctlVerified = true;
                }
            }
        }
        if (!ioctlVerified) {
            EmitDebug("PawnIO module " + candidateName + " exposes no PIO read ioctl.");
            closeFn(candidateHandle);
            continue;
        }

        // Wire the runtime pointers so the live probe below can use ReadByteFromEC.
        dllHandle_ = mod;
        pawnHandle_ = candidateHandle;
        pawnOpen_ = openFn;
        pawnLoad_ = loadFn;
        pawnExec_ = execFn;
        pawnClose_ = closeFn;
        driverKind_ = PortDriverKind::PawnIO;
        available_ = true;

        uint8_t probeCtrl = 0, probeTemp = 0, probeTacho = 0;
        const bool readable = ReadByteFromEC(memMap_.fanCtrlReg, probeCtrl) &&
                              ReadByteFromEC(memMap_.tempBank0Start, probeTemp) &&
                              ReadByteFromEC(memMap_.fanSpeedLowReg, probeTacho);
        // A live EC answers different registers with different bytes; a dead or mirrored
        // window repeats one byte for every offset.
        if (readable && !(probeCtrl == probeTemp && probeTemp == probeTacho)) {
            moduleVerified = true;
            loadedModuleName = candidateName;
            char okBuf[192];
            std::snprintf(okBuf, sizeof(okBuf),
                          "EC port pair 0x%04X/0x%04X live (fanCtrl=0x%02X, temp=0x%02X, tacho=0x%02X).",
                          ecCtrlPort_, ecDataPort_, probeCtrl, probeTemp, probeTacho);
            EmitDebug(okBuf);
            break;
        }

        char failBuf[192];
        std::snprintf(failBuf, sizeof(failBuf),
                      "EC port pair 0x%04X/0x%04X gave no live telemetry (fanCtrl=0x%02X, temp=0x%02X, tacho=0x%02X).",
                      ecCtrlPort_, ecDataPort_, probeCtrl, probeTemp, probeTacho);
        EmitDebug(failBuf);
        available_ = false;
        driverKind_ = PortDriverKind::None;
        pawnHandle_ = nullptr;
        pawnOpen_ = nullptr;
        pawnLoad_ = nullptr;
        pawnExec_ = nullptr;
        pawnClose_ = nullptr;
        dllHandle_ = nullptr;
        closeFn(candidateHandle);
    }

    if (!moduleVerified) {
        EmitDebug("PawnIO opened, but no EC module/port pair produced live telemetry.");
        FreeLibrary(mod);
        return false;
    }

    if (!ecMutex_) {
        ecMutex_ = CreateMutexW(nullptr, FALSE, L"Global\\Access_EC");
    }

    char backend[192];
    std::snprintf(backend, sizeof(backend), "Direct EC (PawnIO · %s @ 0x%04X/0x%04X)",
                  loadedModuleName.c_str(), ecCtrlPort_, ecDataPort_);
    backendName_ = backend;
    EmitDebug("Initialized PawnIO runtime bind using module " + loadedModuleName +
              " on port pair 0x" + std::to_string(ecCtrlPort_) + "/0x" + std::to_string(ecDataPort_));
    return true;
#else
    return false;
#endif
}

bool DynamicEcPortTransport::TryInitTVicPort() {
#ifdef _WIN32
    HMODULE mod = LoadLibraryW(L"TVicPort.dll");
    if (!mod) {
        EmitDebug("TVicPort.dll not present.");
        return false;
    }

    auto openFn = reinterpret_cast<OpenDriverFn>(GetProcAddress(mod, "OpenTVicPort"));
    auto readFn = reinterpret_cast<ReadPortFn>(GetProcAddress(mod, "ReadPort"));
    auto writeFn = reinterpret_cast<WritePortFn>(GetProcAddress(mod, "WritePort"));
    auto closeFn = reinterpret_cast<CloseDriverFn>(GetProcAddress(mod, "CloseTVicPort"));
    if (openFn && readFn && writeFn && openFn()) {
        dllHandle_ = mod;
        readPortFn_ = readFn;
        writePortFn_ = writeFn;
        closeDriverFn_ = closeFn;
        driverKind_ = PortDriverKind::TVicPort;
        available_ = true;
        backendName_ = "Direct EC (TVicPort Runtime Bind)";
        EmitDebug("Initialized TVicPort runtime bind (" + memMap_.mapLabel + ").");
        return true;
    }

    EmitDebug("TVicPort.dll failed OpenTVicPort (likely blocked by HVCI/Core Isolation).");
    FreeLibrary(mod);
    return false;
#else
    return false;
#endif
}

bool DynamicEcPortTransport::Initialize() {
#ifdef _WIN32
    if (memMap_.portType == EcPortType::WmiAcpiOnly) {
        available_ = false;
        driverKind_ = PortDriverKind::None;
        backendName_ = "Direct EC Disabled (WMI/ACPI ARM64)";
        return false;
    }

    // Required fallback order: PawnIO first -> TVicPort second -> (caller falls back to WMI/ACPI)
    if (TryInitPawnIO()) return true;
    if (TryInitTVicPort()) return true;

    available_ = false;
    driverKind_ = PortDriverKind::None;
    backendName_ = "Direct EC Not Loaded (HVCI/No Driver)";
    return false;
#else
    available_ = false;
    driverKind_ = PortDriverKind::None;
    return false;
#endif
}

void DynamicEcPortTransport::Shutdown() {
#ifdef _WIN32
    if (available_) {
        WriteFanLevel(0, 0x80);
        if (profile_.fanCount >= 2) {
            WriteFanLevel(1, 0x80);
        }
    }
    if (driverKind_ == PortDriverKind::PawnIO && pawnClose_ && pawnHandle_) {
        pawnClose_(pawnHandle_);
        pawnHandle_ = nullptr;
    }
    if (driverKind_ == PortDriverKind::TVicPort && closeDriverFn_) {
        closeDriverFn_();
        closeDriverFn_ = nullptr;
    }
    if (ecMutex_) {
        CloseHandle(static_cast<HANDLE>(ecMutex_));
        ecMutex_ = nullptr;
    }
    if (dllHandle_) {
        FreeLibrary(static_cast<HMODULE>(dllHandle_));
        dllHandle_ = nullptr;
    }
    pawnOpen_ = nullptr;
    pawnLoad_ = nullptr;
    pawnExec_ = nullptr;
    pawnClose_ = nullptr;
    readPortFn_ = nullptr;
    writePortFn_ = nullptr;
#endif
    driverKind_ = PortDriverKind::None;
    available_ = false;
}

uint8_t DynamicEcPortTransport::ReadPortByte(uint16_t port) {
#ifdef _WIN32
    if (driverKind_ == PortDriverKind::PawnIO && pawnExec_ && pawnHandle_) {
        uint64_t inArgs[2] = {static_cast<uint64_t>(port), 1ULL};
        uint64_t outVal[1] = {0xFF};
        size_t retSize = 0;
        if (pawnExec_(pawnHandle_, pawnReadProc_.c_str(), inArgs, pawnReadInCount_, outVal, 1, &retSize) >= 0) {
            return static_cast<uint8_t>(outVal[0] & 0xFF);
        }
        return 0xFF;
    }
    if (driverKind_ == PortDriverKind::TVicPort && readPortFn_) {
        return readPortFn_(port);
    }
#else
    (void)port;
#endif
    return 0xFF;
}

void DynamicEcPortTransport::WritePortByte(uint16_t port, uint8_t val) {
#ifdef _WIN32
    if (driverKind_ == PortDriverKind::PawnIO && pawnExec_ && pawnHandle_) {
        uint64_t inArgs[3] = {static_cast<uint64_t>(port), 1ULL, static_cast<uint64_t>(val)};
        size_t retSize = 0;
        pawnExec_(pawnHandle_, pawnWriteProc_.c_str(), inArgs, pawnWriteInCount_, nullptr, 0, &retSize);
        return;
    }
    if (driverKind_ == PortDriverKind::TVicPort && writePortFn_) {
        writePortFn_(port, val);
    }
#else
    (void)port;
    (void)val;
#endif
}

bool DynamicEcPortTransport::WaitForFlags(uint16_t port, uint8_t flags, bool onoff, int timeoutMs) {
#ifdef _WIN32
    for (int t = 0; t < timeoutMs; t += 10) {
        const uint8_t data = ReadPortByte(port);
        const bool flagState = (data & flags) != 0;
        if (flagState == onoff) return true;
        Sleep(10);
    }
#else
    (void)port;
    (void)flags;
    (void)onoff;
    (void)timeoutMs;
#endif
    return false;
}

bool DynamicEcPortTransport::ReadByteFromEC(int offset, uint8_t& outData) {
    if (!available_) return false;
#ifdef _WIN32
    EcMutexGuard ecGuard(ecMutex_);
#endif

    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf | kEcFlagObf, false, 1000)) {
        // Automatic Type1 <-> Type2 EC port failover for 2020-2026 X1/T/P platforms
        if (ecCtrlPort_ == memMap_.cmdPort && memMap_.fallbackCmdPort != 0) {
            ecCtrlPort_ = memMap_.fallbackCmdPort;
            ecDataPort_ = memMap_.fallbackDataPort;
        } else {
            ecCtrlPort_ = memMap_.cmdPort;
            ecDataPort_ = memMap_.dataPort;
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "EC WaitForFlags timeout; switching port pair to 0x%04X/0x%04X.", ecCtrlPort_, ecDataPort_);
        EmitDebug(buf);
        return false;
    }

    WritePortByte(ecCtrlPort_, kEcCmdRead);
    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf, false, 1000)) return false;

    WritePortByte(ecDataPort_, static_cast<uint8_t>(offset));
    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf, false, 1000)) return false;

    // The EC puts the register value in its output buffer; without waiting for OBF the data
    // port returns the address byte just written (observed on ThinkPad T14 Gen 1). Some EC
    // firmwares never raise OBF on this window, so fall through and read anyway on timeout.
    WaitForFlags(ecCtrlPort_, kEcFlagObf, true, 250);

    outData = ReadPortByte(ecDataPort_);
    if (debugSink_) {
        char trace[128];
        std::snprintf(trace, sizeof(trace), "EC read offset 0x%02X -> 0x%02X (status 0x%02X)",
                      offset, outData, ReadPortByte(ecCtrlPort_));
        EmitDebug(trace);
    }
    return true;
}

bool DynamicEcPortTransport::WriteByteToEC(int offset, uint8_t data) {
    if (!available_) return false;
#ifdef _WIN32
    EcMutexGuard ecGuard(ecMutex_);
#endif

    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf | kEcFlagObf, false, 1000)) return false;

    WritePortByte(ecCtrlPort_, kEcCmdWrite);
    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf, false, 1000)) return false;

    WritePortByte(ecDataPort_, static_cast<uint8_t>(offset));
    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf, false, 1000)) return false;

    WritePortByte(ecDataPort_, data);
    if (!WaitForFlags(ecCtrlPort_, kEcFlagIbf, false, 1000)) return false;

    return true;
}

bool DynamicEcPortTransport::ReadTelemetry(EcRawState& outState) {
    if (!available_) {
        outState.valid = false;
        return false;
    }

    uint8_t fanCtrl = 0x80;
    if (!ReadByteFromEC(memMap_.fanCtrlReg, fanCtrl)) return false;
    outState.fan1Ctrl = fanCtrl;
    outState.fan2Ctrl = fanCtrl;

    if (memMap_.supportsDualFanSwitch) {
        if (!WriteByteToEC(memMap_.fanSwitchReg, 0x01)) return false;
        uint8_t lo2 = 0, hi2 = 0;
        if (!ReadByteFromEC(memMap_.fanSpeedLowReg, lo2)) return false;
        if (!ReadByteFromEC(memMap_.fanSpeedHighReg, hi2)) return false;
        lastFan2Rpm_ = DecodeTachometerRpm(lo2, hi2, lastFan2Rpm_, memMap_.rpmGlitchThreshold);
        outState.fan2Rpm = lastFan2Rpm_;
        if (!ReadByteFromEC(memMap_.fanCtrlReg, outState.fan2Ctrl)) return false;
    }

    if (!WriteByteToEC(memMap_.fanSwitchReg, 0x00)) return false;
    uint8_t lo1 = 0, hi1 = 0;
    if (!ReadByteFromEC(memMap_.fanSpeedLowReg, lo1)) return false;
    if (!ReadByteFromEC(memMap_.fanSpeedHighReg, hi1)) return false;
    lastFan1Rpm_ = DecodeTachometerRpm(lo1, hi1, lastFan1Rpm_, memMap_.rpmGlitchThreshold);
    outState.fan1Rpm = lastFan1Rpm_;

    for (int i = 0; i < memMap_.tempBank0Count && i < 8; ++i) {
        uint8_t tempByte = 0;
        if (!ReadByteFromEC(memMap_.tempBank0Start + i, tempByte)) return false;
        outState.rawSensors[static_cast<size_t>(i)] = static_cast<int>(tempByte);
    }
    for (int i = 0; i < memMap_.tempBank1Count && (8 + i) < 12; ++i) {
        uint8_t tempByte = 0;
        if (!ReadByteFromEC(memMap_.tempBank1Start + i, tempByte)) return false;
        outState.rawSensors[static_cast<size_t>(8 + i)] = static_cast<int>(tempByte);
    }

    outState.valid = true;
    return true;
}

bool DynamicEcPortTransport::WriteFanLevel(int fanIndex, int level) {
    if (!available_) return false;
    const uint8_t target = static_cast<uint8_t>(std::clamp(level, 0, 255));

#ifdef _WIN32
    for (int i = 0; i < 5; ++i) {
        if (profile_.fanCount >= 2 && profile_.independentDualFanControl) {
            WriteByteToEC(memMap_.fanSwitchReg, fanIndex == 1 ? 0x01 : 0x00);
            WriteByteToEC(memMap_.fanCtrlReg, target);
            Sleep(100);
            uint8_t verify = 0;
            if (ReadByteFromEC(memMap_.fanCtrlReg, verify) && verify == target) {
                return true;
            }
        } else {
            WriteByteToEC(memMap_.fanSwitchReg, 0x00);
            WriteByteToEC(memMap_.fanCtrlReg, target);
            Sleep(100);
            if (memMap_.supportsDualFanSwitch) {
                WriteByteToEC(memMap_.fanSwitchReg, 0x01);
                WriteByteToEC(memMap_.fanCtrlReg, target);
                Sleep(100);
            }
            WriteByteToEC(memMap_.fanSwitchReg, 0x00);
            uint8_t verify = 0;
            if (ReadByteFromEC(memMap_.fanCtrlReg, verify) && verify == target) {
                return true;
            }
        }
        Sleep(250);
    }
#else
    (void)fanIndex;
    (void)target;
#endif
    return false;
}

bool DynamicEcPortTransport::ToggleBluetooth(bool edr) {
    if (!available_) return false;
    const int offset = edr ? memMap_.btEdrOffset : memMap_.btLegacyOffset;
    const uint8_t mask = edr ? 16 : 32;
    const uint8_t anyway = edr ? 32 : 16;
    uint8_t cur = 0;
    if (!ReadByteFromEC(offset, cur)) return false;
    const uint8_t next = (cur & mask) ? ((cur - mask) | anyway) : ((cur + mask) | anyway);
    if (!WriteByteToEC(offset, next)) return false;
    uint8_t verify = 0;
    if (!ReadByteFromEC(offset, verify)) return false;
    return (verify & mask) != 0;
}

} // namespace tpfan
