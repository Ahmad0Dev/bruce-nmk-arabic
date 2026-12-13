#pragma once

#include "modules/ble/ble_common.h"

// Declare this before the transport member: it stops the host after that
// transport has released its own clients and notification callbacks.
class RfidBleSession {
    bool owned = false;

public:
    RfidBleSession() = default;
    RfidBleSession(const RfidBleSession &) = delete;
    RfidBleSession &operator=(const RfidBleSession &) = delete;
    bool acquire() {
        if (owned) return true;
        if (!stopBLEStack()) return false;
        owned = true;
        return true;
    }
    ~RfidBleSession() {
        if (owned) stopBLEStack();
    }
};
