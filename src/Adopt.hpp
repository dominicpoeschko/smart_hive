#pragma once
#include <aglio/type_descriptor.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <kvasir/Util/StaticString.hpp>
#include <variant>

/// How a node gets the CAN id it reports on. An unadopted node asks on one of the answer
/// channels, the coordinator assigns a channel to its serial number, and takes it away again
/// by naming the channel.
namespace Adopt {
inline constexpr std::uint32_t numAnswerChannels = 60;
inline constexpr std::uint32_t coordinatorId     = 65;
inline constexpr std::uint32_t nodeId            = 66;

using DeviceId = std::array<std::byte, 16>;

struct SetChannel {
    struct Request {
        DeviceId      deviceId{};
        std::uint32_t channel{};
    };
};

struct UnsetChannel {
    struct Request {
        std::uint32_t channel{};
    };
};

struct NeedAdoption {
    struct Request {
        DeviceId                  deviceId{};
        Kvasir::StaticString<128> type{};
    };
};

using RequestSet = std::variant<SetChannel::Request, UnsetChannel::Request, NeedAdoption::Request>;
}   // namespace Adopt
