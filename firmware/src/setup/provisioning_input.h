#pragma once

#include <stddef.h>

struct PairingNetwork {
    char ssid[33] = {};
    char password[64] = {};
};

struct ProvisioningInput {
    PairingNetwork network;
    char setupKey[65] = {};
};

bool parseProvisioningLine(const char* line, size_t length, bool needsSetupKey, ProvisioningInput& output);
