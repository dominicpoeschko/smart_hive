#pragma once
#include "HWConfigCommon.hpp"

namespace HW {
namespace Pin {
    using sda1 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin12));
    using scl1 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin13));
    using vcc1 = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin15));

    using sda2 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin16));
    using scl2 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin17));
    using vcc2 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin18));

    using sda3 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin22));
    using scl3 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin23));
    using vcc3 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin21));
}   // namespace Pin

struct ClockSettings {
    // What peripheryClockInit routes, as Startup resources (atsam_common Clocks.hpp): generator 1
    // (DPLL0 at ClockSpeed / I2CClockDivide) to SERCOM1/2/3, generator 4 (XOSC0 / 1) to CAN0.
    // Each driver claims its core clock at the clockSpeed its config says.
    using Provides = brigand::append<
      ClockTree::
        Provides,   // ProcessorClock<ClockSpeed> (what SysTick counts), Hal::Clk<ClkMain, ClockSpeed>
      brigand::list<
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<1>, clockSpeedValue / i2cClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<2>, clockSpeedValue / i2cClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<3>, clockSpeedValue / i2cClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkCan<0>, crystalSpeed>>>;

    static void coreClockInit() { ClockTree::coreClockInit(); }

    static void peripheryClockInit() {
        using namespace Kvasir::GCLK;
        apply(GenericClockGenerator<1, GeneratorSource::dpll0, i2cClockDivide>::enable(),
              GenericClockGenerator<4, GeneratorSource::xosc0, 1>::enable(),
              Kvasir::Register::sequencePoint,
              PeripheralChannelController<1, Peripheral::sercom1Core>::enable(),
              PeripheralChannelController<1, Peripheral::sercom2Core>::enable(),
              PeripheralChannelController<1, Peripheral::sercom3Core>::enable(),
              PeripheralChannelController<4, Peripheral::can0>::enable());
    }
};

using I2C1Config = I2CConfig<2, Pin::sda1, Pin::scl1>;
using I2C2Config = I2CConfig<1, Pin::sda2, Pin::scl2>;
using I2C3Config = I2CConfig<3, Pin::sda3, Pin::scl3>;

/// Broadcast and the adoption coordinator.
using CANConfig = CANConfigBase<2>;

}   // namespace HW
