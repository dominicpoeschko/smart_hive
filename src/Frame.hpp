#pragma once
#include "Packet.hpp"

#include <aglio/type_descriptor.hpp>
#include <array>
#include <cstddef>
#include <optional>

namespace Frame {

inline constexpr std::size_t sensorsPerSpike = 5;
inline constexpr std::size_t spikes          = 6;

/// One probe: five temperatures along it, and the humidity of the one SHT30 among them.
struct Spike {
    std::array<std::optional<float>, sensorsPerSpike> temperatures{};
    std::optional<float>                              humidity{};
};

using Data   = std::array<Spike, spikes>;
using Packet = Hive::Packet<Data>;

}   // namespace Frame
