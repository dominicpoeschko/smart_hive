#pragma once
#include <aglio/type_descriptor.hpp>
#include <chrono>

namespace Hive {

/// What a node sends on its channel when the coordinator asks (a message on id 0): its
/// uptime and the board's readings.
template<typename Data>
struct Packet {
    std::chrono::nanoseconds runtime{};
    Data                     data{};
};

}   // namespace Hive
