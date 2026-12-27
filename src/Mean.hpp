#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

/// The mean of the last N values, there once N have been seen. What
/// Kvasir::MeanBuilderBuffered was for the load cells, with the sum kept in 64 bits - 512 codes
/// of 24 bits do not fit the 32 the old one added them up in - and the division in integers:
/// the FPU is single precision, and a double would go through the soft-float library only to
/// be narrowed again.
template<std::size_t N>
struct WindowMean {
    static_assert(N > 0);
    static_assert(N <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())
                         / (std::uint64_t{1} << 31U),
                  "N values of 32 bits have to fit the 64-bit sum");

    constexpr void push(std::int32_t v) {
        if(filled_) { sum_ -= buffer_[index_]; }
        sum_ += v;
        buffer_[index_] = v;
        if(++index_ == N) {
            index_  = 0;
            filled_ = true;
        }
    }

    /// Rounded to the nearest code; empty until the window is full, because a mean over fewer
    /// values is not the same measurement.
    [[nodiscard]] constexpr std::optional<std::int32_t> value() const {
        if(!filled_) { return std::nullopt; }
        constexpr auto n    = static_cast<std::int64_t>(N);
        auto const     half = sum_ >= 0 ? n / 2 : -(n / 2);
        return static_cast<std::int32_t>((sum_ + half) / n);
    }

private:
    std::array<std::int32_t, N> buffer_{};
    std::int64_t                sum_{};
    std::size_t                 index_{};
    bool                        filled_{};
};

namespace WindowMeanTest {
inline constexpr auto after = [](std::initializer_list<std::int32_t> values) {
    WindowMean<4> mean{};
    for(auto const v : values) { mean.push(v); }
    return mean.value();
};

static_assert(!after({})
                && !after({1,
                           2,
                           3}),
              "no value before the window is full");
static_assert(after({1,
                     2,
                     3,
                     4})
                == 3,
              "10 / 4 rounds to 3");
static_assert(after({-1,
                     -2,
                     -3,
                     -4})
                == -3,
              "rounding is symmetric");
static_assert(after({100,
                     100,
                     100,
                     100,
                     0,
                     0,
                     0,
                     0})
                == 0,
              "old values leave the window");
static_assert(after({0x7F'FFFF,
                     0x7F'FFFF,
                     0x7F'FFFF,
                     0x7F'FFFF})
                == 0x7F'FFFF,
              "full-scale codes do not overflow");
}   // namespace WindowMeanTest
