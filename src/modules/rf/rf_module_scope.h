#pragma once

#include "rf_utils.h"

// Construct only after this scope has successfully initialized the RF module.
// deinitRfModule idles the radio and deselects it; it does not end shared SPI.
class RfModuleCleanup {
public:
    RfModuleCleanup() = default;
    RfModuleCleanup(const RfModuleCleanup &) = delete;
    RfModuleCleanup &operator=(const RfModuleCleanup &) = delete;
    ~RfModuleCleanup() { deinitRfModule(); }
};
