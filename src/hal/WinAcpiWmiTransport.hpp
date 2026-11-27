#pragma once

#include "IEcTransport.hpp"

#include <string>

namespace tpfan {

struct HostHardwareInfo {
    std::string smbiosVersion;
    std::string systemSku;
    std::string cpuBrand;
    CpuArchitecture cpuArch = CpuArchitecture::IntelCoreUltra;
    bool isArm64 = false;
    bool isThinkPad = false;
};

class WinAcpiWmiTransport final : public IEcTransport {
public:
    explicit WinAcpiWmiTransport(const ThinkPadModelProfile& profile);
    ~WinAcpiWmiTransport() override;

    static HostHardwareInfo DetectHostHardware();

    bool Initialize() override;
    void Shutdown() override;

    std::string Name() const override { return "Native Windows WMI/ACPI (Zero-Driver, HVCI-Safe)"; }
    TransportTier Tier() const override { return TransportTier::NativeWmiAcpi; }
    bool SupportsRawEcWrite() const override { return false; }

    bool ReadTelemetry(EcRawState& outState) override;
    bool WriteFanLevel(int fanIndex, int level) override;
    bool ToggleBluetooth(bool edr) override;

private:
    ThinkPadModelProfile profile_;
    bool initialized_ = false;
    uint8_t requestedFan1Ctrl_ = 0x80;
    uint8_t requestedFan2Ctrl_ = 0x80;
    bool btState_ = false;
#ifdef _WIN32
    void* wbemLocator_ = nullptr;
    void* wbemServices_ = nullptr;
    bool coInitialized_ = false;
#endif
};

} // namespace tpfan
