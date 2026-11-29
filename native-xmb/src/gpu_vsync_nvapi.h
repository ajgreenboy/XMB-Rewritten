// The driver half of the Force VSync helper: NVIDIA's Driver Settings (DRS) API, reached through nvapi64.dll.
// Windows only; the rules about what to write live in gpu_vsync.h. Only the CURRENT GLOBAL profile is ever opened.
#pragma once

#include <cstdint>
#include <string>

namespace xmb::gpuvsync {

class Drs {
public:
    enum class Open { Ok, NoLibrary, NoDevice, Error };
    struct Reading {
        bool userSet = false;       // the profile holds a user value (not the driver's predefined one)
        std::uint32_t value = 0;
    };

    Drs();
    ~Drs();
    Drs(const Drs&) = delete;
    Drs& operator=(const Drs&) = delete;

    // Loads nvapi64.dll from the system folder, starts NVAPI and a DRS session on the driver's stored settings, and finds
    // the current global profile. `message` explains a failure.
    Open open(std::string& message);

    bool read(Reading& reading, std::string& message);         // the VSync mode of the global profile
    bool write(std::uint32_t value, std::string& message);     // set it as a user value, then save
    bool remove(std::string& message);                         // delete the user value, then save

    const std::string& profileName() const { return profile_; }
    const std::string& driverVersion() const { return driver_; }
    // True when the last failure was the driver refusing for lack of administrator rights.
    bool accessDenied() const { return accessDenied_; }

private:
    struct Impl;
    Impl* impl_;
    std::string profile_, driver_;
    bool accessDenied_ = false;
};

// True when this process runs with an elevated token (a standard user, or an administrator without the prompt, is false).
bool processIsElevated();

}  // namespace xmb::gpuvsync
