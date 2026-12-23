#pragma once

#include "xrCore/_std_extensions.h"

struct ALDeviceDesc
{
    string256 name = { 0 };
    ALDeviceDesc(pcstr nm) { xr_strcpy(name, nm); }
};

class ALDeviceList
{
    xr_vector<ALDeviceDesc> m_devices;
    string256 m_defaultDeviceName;

    void Enumerate();
    void IterateAndAddDevicesString(pcstr devices);

public:
    ALDeviceList();

    [[nodiscard]]
    size_t GetNumDevices() const { return m_devices.size(); }

    [[nodiscard]]
    const ALDeviceDesc& GetDeviceDesc(size_t index) const { return m_devices[index]; }

    [[nodiscard]]
    pcstr GetDeviceName(size_t index) const;

    // The device the system played on when the list was made.
    [[nodiscard]]
    pcstr GetDefaultDeviceName() const { return m_defaultDeviceName; }

    void SelectBestDevice();
};
