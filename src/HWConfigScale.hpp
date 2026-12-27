#pragma once
#include "HWConfigCommon.hpp"
#include "chip/atsam_common/Sercom_SPI.hpp"

namespace HW {
inline constexpr auto spiClockDivide = 8;

/// The scale's three sensor buses are named for what is on them. They are the same SERCOMs
/// and pins as the frame's buses 1, 3 and 2; only the first supply pin differs, because PB15
/// is the AD7124's DOUT here.
namespace Pin {
    using SdaCo2 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin12));
    using SclCo2 = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin13));
    using VccCo2 = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin11));

    using SdaClimate = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin22));
    using SclClimate = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin23));
    using VccClimate = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin21));

    using SdaVoc = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin16));
    using SclVoc = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin17));
    using VccVoc = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin18));

    using din  = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin12));
    using sclk = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin13));
    using cs   = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin14));
    using dout = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin15));
}   // namespace Pin

struct ClockSettings {
    // What peripheryClockInit routes, as Startup resources (atsam_common Clocks.hpp): generator 1
    // (DPLL0 at ClockSpeed / I2CClockDivide) to SERCOM1/2/3, generator 3
    // (DPLL0 at ClockSpeed / SPIClockDivide) to SERCOM4, generator 4 (XOSC0 / 1) to CAN0.
    // Each driver claims its core clock at the clockSpeed its config says.
    using Provides = brigand::append<
      ClockTree::
        Provides,   // ProcessorClock<ClockSpeed> (what SysTick counts), Hal::Clk<ClkMain, ClockSpeed>
      brigand::list<
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<1>, clockSpeedValue / i2cClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<2>, clockSpeedValue / i2cClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<3>, clockSpeedValue / i2cClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<4>, clockSpeedValue / spiClockDivide>,
        Kvasir::Hal::Clk<Kvasir::Clocks::ClkCan<0>, crystalSpeed>>>;

    static void coreClockInit() { ClockTree::coreClockInit(); }

    static void peripheryClockInit() {
        using namespace Kvasir::GCLK;
        apply(GenericClockGenerator<1, GeneratorSource::dpll0, i2cClockDivide>::enable(),
              GenericClockGenerator<3, GeneratorSource::dpll0, spiClockDivide>::enable(),
              GenericClockGenerator<4, GeneratorSource::xosc0, 1>::enable(),
              Kvasir::Register::sequencePoint,
              PeripheralChannelController<1, Peripheral::sercom1Core>::enable(),
              PeripheralChannelController<1, Peripheral::sercom2Core>::enable(),
              PeripheralChannelController<1, Peripheral::sercom3Core>::enable(),
              PeripheralChannelController<3, Peripheral::sercom4Core>::enable(),
              PeripheralChannelController<4, Peripheral::can0>::enable());
    }
};

using I2CCo2Config     = I2CConfig<2, Pin::SdaCo2, Pin::SclCo2>;
using I2CClimateConfig = I2CConfig<3, Pin::SdaClimate, Pin::SclClimate>;
using I2CVocConfig     = I2CConfig<1, Pin::SdaVoc, Pin::SclVoc>;

/// The AD7124 on sercom4, mode 3 (SCLK idles high, data on the rising edge).
struct SPIConfig {
    static constexpr auto clockSpeed = clockSpeedValue / spiClockDivide;

    static constexpr auto instance        = 4;
    static constexpr auto misoPinLocation = Pin::dout{};
    static constexpr auto mosiPinLocation = Pin::din{};
    static constexpr auto sclkPinLocation = Pin::sclk{};
    static constexpr auto csPinLocation   = Kvasir::Io::NotUsed<>{};
    static constexpr auto baudRate        = 7'500'000;
    static constexpr auto mode            = Kvasir::Hal::ClockMode::mode3;
    static constexpr auto isrPriority     = 1;
};

/// Broadcast, the adoption coordinator, and the calibration coordinator.
using CANConfig = CANConfigBase<3>;

}   // namespace HW
