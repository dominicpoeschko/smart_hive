#pragma once
#include "Adopt.hpp"

#include <chip/atsam_common/Serial_Number.hpp>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <kvasir/Runtime/AnnouncedReset.hpp>
#include <kvasir/Util/StaticString.hpp>

/// The chip's 128-bit serial number: what the coordinator knows a node by.
struct ID {
    [[nodiscard]] static Adopt::DeviceId operator()() { return Kvasir::serialNumber(); }
};

/// Project, target and version, so the coordinator can tell a scale from a frame.
struct ProductType {
    [[nodiscard]] static constexpr Kvasir::StaticString<128> operator()() {
        return Kvasir::StaticString<128>{CMakeGitVersion::nameTargetVersion};
    }
};

/// The watchdog, run by the application (chip_atsam_common Wdt.hpp): the fixed 1.024 kHz CLK_WDT_OSC, 8 s
/// (CONFIG.PER 0xA, 8192 cycles) - long against a main-loop pass, which the 100 ms CAN send timeout and a flash write
/// of the calibration bound.
struct WatchdogConfig {
    static constexpr auto overrunTime = std::chrono::seconds{8};
};

using Watchdog = Kvasir::Watchdog<WatchdogConfig>;

// fed while an announced reset waits for the log printer (kvasir/Runtime/AnnouncedReset.hpp)
template<>
struct Kvasir::AnnouncedReset::WatchdogFor<Kvasir::Tag::User> {
    using type = ::Watchdog;
};
