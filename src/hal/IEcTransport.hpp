#pragma once

#include "../core/Types.hpp"
#include <string>

namespace tpfan {

class IEcTransport {
public:
    virtual ~IEcTransport() = default;

    virtual bool Initialize() = 0;
    virtual void Shutdown() = 0;

    virtual std::string Name() const = 0;
    virtual TransportTier Tier() const = 0;
    virtual bool SupportsRawEcWrite() const = 0;

    virtual bool ReadTelemetry(EcRawState& outState) = 0;
    virtual bool WriteFanLevel(int fanIndex, int level) = 0;
    virtual bool ToggleBluetooth(bool edr) = 0;
};

} // namespace tpfan
