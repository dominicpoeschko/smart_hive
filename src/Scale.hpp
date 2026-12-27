#pragma once
#include "Packet.hpp"

#include <aglio/type_descriptor.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace Scale {

inline constexpr std::size_t loadCells = 4;

/// A reading is empty while its sensor has none to give. `weight` is the calibrated sum of the
/// four cells' means and is empty until every mean has a full window behind it.
struct Data {
    std::array<std::int32_t, loadCells> rawWeights{};
    std::optional<float>                weight{};
    std::optional<float>                temperature{};
    std::optional<float>                humidity{};
    std::optional<float>                pressure{};
    std::optional<float>                co2{};
    std::optional<float>                voc{};
};

using Packet = Hive::Packet<Data>;

}   // namespace Scale
