#pragma once
// What the scale and the frame board share: the same MCU, crystal, clock tree, CAN transceiver
// and LED. HWConfigScale.hpp and HWConfigFrame.hpp add their own pins and buses.

// uc_log.hpp reads kvasir_config.hpp (log sink, log clock) before anything else; every other header in
// any order.
#include "chip/chip.hpp"
#include "uc_log/uc_log.hpp"
//
#include "chip/atsam_common/DMAC.hpp"
#include "kvasir/Runtime/CrcImageEngine.hpp"   // the hook specialised below

// The image's run-time CRCs (Kvasir::Crc::ImageEngine: the scale's CalibStore cells, CRC-32/ISO-HDLC) on the DMAC's
// CRC engine, fed by the CPU - no DMA channel, nothing to list (chip_atsam_common DMAC.hpp, Kvasir::DmaCrc::Dmac);
// here, before ScaleSensorManager.hpp's CellStore, in the header every TU includes. The CAN frames' CRC-16
// (CanPacket.hpp) has been on the same engine all along: both run from the main loop, one at a time.
template<>
struct Kvasir::Crc::ImageEngines<Kvasir::Tag::User> {
    using type = Kvasir::DmaCrc::Dmac;
};

namespace HW {
inline constexpr auto crystalSpeed   = 8'000'000;
inline constexpr auto i2cClockDivide = 128;

using ComBackend = uc_log::ComBackend<uc_log::Tag::User>;

namespace Pin {
    using can_tx = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin24));
    using can_rx = decltype(makePinLocation(Kvasir::Io::portA, Kvasir::Io::pin25));

    using led = decltype(makePinLocation(Kvasir::Io::portB, Kvasir::Io::pin1));
}   // namespace Pin

/// XOSC0 8 MHz -> FDPLL0 -> GCLK0 at 120 MHz, chip_atsame51's Tree (chip/ClockTree.hpp: XOSC0, XOSCRDY, FDPLL0,
/// CLKRDY, errata 2.13.1's settle, AUTOWS, the CMCC, GCLK0 - every wait bounded). The static_assert is the arithmetic,
/// in whole numbers (SAM D5x/E5x data sheet DS60001507N, 28.6.5): the reference is fXOSC / (2 * (DIV + 1)) ("XOSC
/// Reference Clock Divider"), the DPLL multiplies it by LDR + 1 + LDRFRAC/32, and GCLK0 divides by gclkDiv. 8 MHz / 6
/// = 1.33 MHz, inside the 32 kHz to 3.2 MHz the FDPLL takes, times 90 = 120 MHz, inside its 96 to 200 MHz.
///
/// ... and inside the FDPLL200M's ranges (f_IN 32 kHz..3.2 MHz, f_OUT 96..200 MHz: Table 54-53, chip/ClockLimits.hpp;
/// checkedSetting asserts them) and f_CPU max 120 MHz (Table 54-6: the Tree asserts it). The numbers stay this
/// firmware's own (`.dpll`): the solver would pick DIV 1, LDR 59 (2 MHz x 60). The errata's LBYPASS + WUF (DS80000748T
/// 2.13.1, revisions A and D) and its 10 ms settle are on whatever the silicon revision (DSU.DID, unknown until the
/// board is read): they only let the clock through a false unlock, and cost the settle once per boot. XOSCCTRL.STARTUP
/// 0xE: 16384 OSCULP32K cycles, ~0.5 s (28.8.6); XOSC0 and FDPLL0 run in standby.
using ClockTree = Kvasir::Clocks::Sam::Tree<{
  .cpu            = clockSpeedValue,
  .source         = {.hz = crystalSpeed},
  .dpll           = Kvasir::DPLL::checkedSetting<crystalSpeed, 2, 89>(),
  .dpllRunStandby = true,
  .xosc           = {.runStandby = true, .startup = 0xE}
}>;
static_assert(std::uint64_t{crystalSpeed}
                  * ((ClockTree::dpll.ldr + 1) * 32 + ClockTree::dpll.ldrFrac)
                == std::uint64_t{clockSpeedValue} * 32 * 2 * (ClockTree::dpll.div + 1)
                     * ClockTree::dpll.gclkDiv,
              "ClockSpeed is not what XOSC0, the FDPLL ratio and the dividers make");

/// CAN runs off the crystal (GCLK4), not the PLL. Filters: the scale listens for one id more
/// than the frame (its calibration), so the count is the board's; MainImpl sets them.
template<std::size_t Filters>
struct CANConfigBase {
    static constexpr auto clockSpeed = crystalSpeed;

    static constexpr auto instance          = 0;
    static constexpr auto rxPinLocation     = Pin::can_rx{};
    static constexpr auto txPinLocation     = Pin::can_tx{};
    static constexpr auto baudRate          = 500'000;
    static constexpr auto isrPriority       = 3;
    static constexpr auto rejectNonMatching = true;
    static constexpr auto filterSize        = Filters;
};

/// The three sensor buses are the same but for the SERCOM and its pins, at the 10 kHz these
/// boards have always run them at.
template<int Instance, typename Sda, typename Scl>
struct I2CConfig {
    static constexpr auto clockSpeed = clockSpeedValue / i2cClockDivide;

    static constexpr auto instance       = Instance;
    static constexpr auto sdaPinLocation = Sda{};
    static constexpr auto sclPinLocation = Scl{};
    static constexpr auto baudRate       = 10'000;
    static constexpr auto isrPriority    = 1;
};

struct PinConfig {
    static constexpr auto initStepPinConfig = list(makeOutput(Pin::led{}));
};

}   // namespace HW
