#pragma once
// The chip descriptions this firmware needs and kvasir_devices does not have: the BMP384, an
// SGP40 measured with the hive's own temperature and humidity, and the frame probes' sensors,
// which speak the SHT3x protocol at addresses the SHT3x description does not list.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/Device.hpp>
#include <kvasir/Devices/I2C/Quantities.hpp>
#include <kvasir/Devices/I2C/chips/Sgp40.hpp>
#include <kvasir/Devices/I2C/chips/Sht3x.hpp>
#include <kvasir/Util/using_literals.hpp>
#include <span>
#include <string_view>

namespace Hive::Chips {

using namespace Kvasir::I2C;
namespace Engine = Kvasir::Engine;

/// Bosch BMP384 (register-compatible with the BMP388; checked against the BMP388 data sheet
/// BST-BMP388-DS001). Bring-up: the 21 trimming bytes from 0x31 (Table 22), then PWR_CTRL
/// 0x1B = 0x33 (normal mode, pressure and temperature on, 4.3.16), ODR 0x1D = 0x02 (50 Hz,
/// 4.3.19), OSR 0x1C = 0x03 (pressure x8, temperature x1, 4.3.17) and CONFIG 0x1F = 0x04
/// (IIR coef_3, 4.3.20) - the settings this firmware has always used. Data: six bytes from
/// 0x04, pressure then temperature, 24 bit little-endian each (4.3.4). Compensation is the
/// floating-point reference implementation of appendix 9; the target has an FPU.
///
/// The driver this replaces scaled NVM_PAR_P11 by 2^64. Appendix 9.1 says 2^65, which is what
/// is used here; the term is cubic in the raw pressure and small, so old and new readings
/// differ by little.
struct Bmp384 {
    static constexpr std::string_view name = "BMP384";
    static constexpr std::array       identity{
      Engine::RegisterCheck{.name      = "chip-id",
                            .reg       = 0x00,
                            .width     = 1,
                            .bigEndian = true,
                            .mask      = 0xFF,
                            .expect    = 0x50U},
    };
    static constexpr Address7                address = 0x76;   ///< the default; SDO high: 0x77
    static constexpr std::array<Address7, 2> addresses{0x76, 0x77};
    static constexpr std::size_t             registerBytes = 1;
    static constexpr auto                    startupDelay  = 20ms;

    static constexpr std::array init{
      Engine::Step::read({.reg = 0x31, .count = 21, .offset = 0}),
      Engine::Step::write({.reg = 0x1B, .payload = {0x33}}),
      Engine::Step::write({.reg = 0x1D, .payload = {0x02}}),
      Engine::Step::write({.reg = 0x1C, .payload = {0x03}}),
      Engine::Step::write({.reg = 0x1F, .payload = {0x04}, .delay = 40ms}),
    };

    /// The trimming coefficients as appendix 9.1 scales them.
    struct State {
        float        t1{}, t2{}, t3{};
        float        p1{}, p2{}, p3{}, p4{}, p5{}, p6{}, p7{}, p8{}, p9{}, p10{}, p11{};
        std::uint8_t deviceId{};
    };

    static constexpr void identified(std::span<std::uint32_t const> ids,
                                     State&                         state) {
        if(!ids.empty()) { state.deviceId = static_cast<std::uint8_t>(ids.front()); }
    }

    [[nodiscard]] static constexpr bool setup(Kvasir::Bytes data,
                                              State&        s) {
        // Powers of two are exact in a float, and consteval makes each a constant rather than
        // a loop at every bring-up.
        constexpr auto pow2 = [](int n) consteval {
            float v = 1.0F;
            for(int i = 0; i < n; ++i) { v *= 2.0F; }
            return v;
        };
        // Table 22: T1 u16, T2 u16, T3 s8, P1 s16, P2 s16, P3 s8, P4 s8, P5 u16, P6 u16, P7 s8,
        // P8 s8, P9 s16, P10 s8, P11 s8, from 0x31 up.
        s.t1  = static_cast<float>(data.le16(0)) * pow2(8);
        s.t2  = static_cast<float>(data.le16(2)) / pow2(30);
        s.t3  = static_cast<float>(data.s8(4)) / pow2(48);
        s.p1  = (static_cast<float>(data.s16le(5)) - pow2(14)) / pow2(20);
        s.p2  = (static_cast<float>(data.s16le(7)) - pow2(14)) / pow2(29);
        s.p3  = static_cast<float>(data.s8(9)) / pow2(32);
        s.p4  = static_cast<float>(data.s8(10)) / pow2(37);
        s.p5  = static_cast<float>(data.le16(11)) * pow2(3);
        s.p6  = static_cast<float>(data.le16(13)) / pow2(6);
        s.p7  = static_cast<float>(data.s8(15)) / pow2(8);
        s.p8  = static_cast<float>(data.s8(16)) / pow2(15);
        s.p9  = static_cast<float>(data.s16le(17)) / pow2(48);
        s.p10 = static_cast<float>(data.s8(19)) / pow2(48);
        s.p11 = static_cast<float>(data.s8(20)) / pow2(65);
        // An erased or absent NVM reads all ones or all zeros; neither is a trimmed part.
        return data.le16(0) != 0 && data.le16(0) != 0xFFFF;
    }

    struct Measurement {
        static constexpr auto       period = 1s;
        static constexpr std::array steps{Engine::Step::read({.reg = 0x04, .count = 6})};

        struct Sample {
            CentiDegC temperature{};   ///< 0.01 degC
            Pascal    pressure{};
        };

        [[nodiscard]] static constexpr Engine::Outcome<Sample> decode(Kvasir::Bytes data,
                                                                      State const&  c) {
            auto const adcP = static_cast<float>(data.le24(0));
            auto const adcT = static_cast<float>(data.le24(3));

            // 9.2
            float const d1   = adcT - c.t1;
            float const tLin = d1 * c.t2 + (d1 * d1) * c.t3;

            // 9.3
            float const out1
              = c.p5 + c.p6 * tLin + c.p7 * (tLin * tLin) + c.p8 * (tLin * tLin * tLin);
            float const out2
              = adcP * (c.p1 + c.p2 * tLin + c.p3 * (tLin * tLin) + c.p4 * (tLin * tLin * tLin));
            float const out3 = (adcP * adcP) * (c.p9 + c.p10 * tLin) + (adcP * adcP * adcP) * c.p11;
            float const pressure = out1 + out2 + out3;

            // 300 to 1250 hPa and -40 to +85 degC are the part's operating range (Table 1,
            // Table 2); anything else is a bad frame or bad coefficients, and would not
            // survive the conversions to integers below either.
            if(!(pressure > 30'000.0F && pressure < 125'000.0F) || !(tLin > -40.0F && tLin < 85.0F))
            {
                return Engine::Outcome<Sample>::reject();
            }

            auto const centi = tLin * 100.0F;
            Sample     sample{};
            sample.temperature = Kvasir::Units::centiDegC(
              static_cast<std::int32_t>(centi < 0.0F ? centi - 0.5F : centi + 0.5F));
            sample.pressure = Kvasir::Units::pascal(static_cast<std::int32_t>(pressure));
            return Engine::Outcome<Sample>::ok(sample);
        }
    };

    using Reads = Engine::List<Measurement>;
};

/// The SGP40 measured with the hive's temperature and humidity instead of the description's
/// fixed 50 %RH and 25 degC: measure_raw_signal 0x260F takes the two as words in the SHT3x's
/// own tick scale (SGP40 data sheet v1.2, Table 10: RH ticks = %RH * 65535 / 100,
/// T ticks = (degC + 45) * 65535 / 175), so the SHT30's raw words go in unconverted, as they
/// always have in this firmware. The group is on demand - the application asks once a second
/// with the latest words - and everything else is Kvasir::I2C::Chips::Sgp40's.
struct Sgp40Compensated : Kvasir::I2C::Chips::Sgp40 {
    struct Raw {
        struct Request {
            std::uint16_t humidityTicks{0x8000};      ///< 50 %RH
            std::uint16_t temperatureTicks{0x6666};   ///< 25 degC

            /// From 0.01 degC and 0.01 %RH, by Table 10, rounded and held to the 16 bits.
            [[nodiscard]] static constexpr Request from(std::int32_t  centiDegC,
                                                        std::uint32_t centiPercent) {
                constexpr auto ticks = [](std::int64_t numerator, std::int64_t span) {
                    return static_cast<std::uint16_t>(
                      std::clamp<std::int64_t>((numerator * 65535 + span / 2) / span, 0, 65535));
                };
                return {.humidityTicks    = ticks(centiPercent, 100'00),
                        .temperatureTicks = ticks(std::int64_t{centiDegC} + 45'00, 175'00)};
            }
        };

        static constexpr std::array steps{
          Engine::Step::commandBuffer({.offset = 0, .count = 8, .delay = 30ms}),
          Engine::Step::receive({.count = 3, .offset = 8}),
        };

        static constexpr void prepare(Request const&       r,
                                      std::span<std::byte> buffer) {
            auto const rh = Kvasir::Sensirion::framed(r.humidityTicks);
            auto const t  = Kvasir::Sensirion::framed(r.temperatureTicks);
            // Command, then the two words, each with its CRC: 2 + 3 + 3 bytes.
            auto const toByte = [](auto b) { return std::byte{b}; };
            buffer[0]         = std::byte{0x26};
            buffer[1]         = std::byte{0x0F};
            std::ranges::transform(rh, buffer.subspan(2, rh.size()).begin(), toByte);
            std::ranges::transform(t, buffer.subspan(2 + rh.size(), t.size()).begin(), toByte);
        }

        struct Sample {
            std::uint16_t ticks{};
        };

        [[nodiscard]] static constexpr Engine::Outcome<Sample> decode(Kvasir::Bytes data) {
            if(!Kvasir::Sensirion::wordOk(data, 8)) { return Engine::Outcome<Sample>::reject(); }
            return Engine::Outcome<Sample>::ok({data.be16(8)});
        }
    };

    using Reads = Engine::List<Raw>;
};

static_assert(Sgp40Compensated::Raw::Request::from(25'00,
                                                   50'00)
                    .humidityTicks
                  == 0x8000
                && Sgp40Compensated::Raw::Request::from(25'00,
                                                        50'00)
                       .temperatureTicks
                     == 0x6666,
              "25 degC and 50 %RH are the data sheet's default words");
static_assert(Sgp40Compensated::Raw::Request::from(-60'00,
                                                   0)
                    .temperatureTicks
                  == 0
                && Sgp40Compensated::Raw::Request::from(-60'00,
                                                        0)
                       .humidityTicks
                     == 0
                && Sgp40Compensated::Raw::Request::from(200'00,
                                                        120'00)
                       .temperatureTicks
                     == 0xFFFF
                && Sgp40Compensated::Raw::Request::from(200'00,
                                                        120'00)
                       .humidityTicks
                     == 0xFFFF,
              "out-of-range readings saturate");

/// A sensor of a frame probe. The probes answer the SHT3x command set - the driver this
/// replaces checked both CRCs of the six-byte result on every one of them - at 0x4A and 0x4B as
/// well as the SHT30's 0x44, so this is Sht3x with a longer address list.
struct ProbeSht : Kvasir::I2C::Chips::Sht3x {
    static constexpr std::string_view        name = "probe SHT";
    static constexpr std::array<Address7, 4> addresses{0x44, 0x45, 0x4A, 0x4B};
};

}   // namespace Hive::Chips
