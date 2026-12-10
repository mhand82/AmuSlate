#pragma once

#include "device_pairing_client.h"
#include <nvs.h>

class NvsDevicePairingStore final : public DevicePairingStore {
public:
    NvsDevicePairingStore(const char* nvsPartition, const char* keyPartition);
    ~NvsDevicePairingStore() override;
    NvsDevicePairingStore(const NvsDevicePairingStore&) = delete;
    NvsDevicePairingStore& operator=(const NvsDevicePairingStore&) = delete;

    // Requires factory-provisioned encrypted keys and an independent NVS
    // partition. It neither generates keys nor erases an existing partition.
    bool begin();

    ReadResult read(DevicePairingRecord& record) override;
    bool write(const DevicePairingRecord& record) override;
    bool clear() override;

private:
    const char* _nvsPartition;
    const char* _keyPartition;
    nvs_handle_t _handle = 0;
};
