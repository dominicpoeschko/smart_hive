#pragma once
#include "Scale.hpp"

#include <aglio/type_descriptor.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <variant>

/// The scale's four factors, one per load cell, set and read back over CAN.
namespace Calib {
inline constexpr std::uint32_t coordinatorId = 1000;
inline constexpr std::uint32_t nodeId        = 1001;

using DeviceId = std::array<std::byte, 16>;
using Factors  = std::array<float, Scale::loadCells>;

struct SetCalib {
    struct Request {
        DeviceId deviceId{};
        Factors  calib{};
    };
};

struct GetCalib {
    struct Request {
        DeviceId deviceId{};
    };

    struct Response {
        Factors calib{};
    };
};

using RequestSet  = std::variant<SetCalib::Request, GetCalib::Request>;
using ResponseSet = std::variant<GetCalib::Response>;
}   // namespace Calib
