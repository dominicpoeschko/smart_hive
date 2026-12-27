#pragma once
#include <cstdint>
#include <kvasir/Io/Claims.hpp>
#include <kvasir/Io/Io.hpp>

/// Which pin level switches a supply on.
enum class Polarity : std::uint8_t { activeHigh, activeLow };

/// A sensor supply on a GPIO, as Kvasir::I2C::PowerRail wants its switch. The pin starts as an
/// input out of reset, so the first off() or on() also makes it an output.
template<typename Pin, Polarity P>
struct Supply {
    using Claims = Kvasir::Io::PinClaims<Pin>;

    static void off() noexcept { drive(P == Polarity::activeLow); }

    static void on() noexcept { drive(P == Polarity::activeHigh); }

private:
    static void drive(bool high) noexcept {
        if(high) {
            apply(set(Pin{}));
        } else {
            apply(clear(Pin{}));
        }
        apply(makeOutput(Pin{}));
    }
};

/// A sensor bus as the managers take it: the I2C engine's bus and the supply behind it.
template<typename Engine, typename VccPin, Polarity P = Polarity::activeHigh>
struct SensorBus {
    using I2c = Engine;
    using Vcc = Supply<VccPin, P>;
};
