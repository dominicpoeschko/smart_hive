#pragma once

#include "HWConfigScale.hpp"
///
#include "chip/atsam_common/CAN.hpp"
#include "chip/atsam_common/DMAC.hpp"
#include "chip/atsam_common/Sercom_I2CQueued.hpp"
#include "chip/atsam_common/Sercom_SPIQueued.hpp"

#include <kvasir/Runtime/Standard.hpp>
#include <kvasir/StartUp/StartUp.hpp>

using Clock = HW::SystickClock;
// the fault handler, the stack protector, a boot-loop guard and the boot report (kvasir/Runtime/Standard.hpp)
using Runtime = Kvasir::Runtime::Standard<Clock>;

// One or two parts a bus, and the engine keeps at most one request per device in flight. 16
// bytes hold its completion callback.
using I2CCo2     = Kvasir::Sercom::I2C::I2CBehaviorQueued<HW::I2CCo2Config, Clock, 2, 16>;
using I2CClimate = Kvasir::Sercom::I2C::I2CBehaviorQueued<HW::I2CClimateConfig, Clock, 4, 16>;
using I2CVoc     = Kvasir::Sercom::I2C::I2CBehaviorQueued<HW::I2CVocConfig, Clock, 2, 16>;

using Can = Kvasir::CAN::CANBehavior<HW::CANConfig, Clock>;

struct DmacConfig {
    static constexpr auto numberOfChannels = 2;
};

using Dma = Kvasir::DMAC::DmaBase<DmacConfig>;
/// The queued SERCOM SPI master (kvasir_devices SPI/QueueCore.hpp); ScaleSensorManager::turn() runs
/// its turn().
using Spi = Kvasir::Sercom::SPI::SPIQueued<HW::SPIConfig,
                                           Clock,
                                           Dma,
                                           Kvasir::DMAC::DMAChannel::ch0,
                                           Kvasir::DMAC::DMAChannel::ch1,
                                           Kvasir::DMAC::DMAPriority::p0>;

using Startup = Kvasir::Startup::Startup<HW::ClockSettings,
                                         HW::PinConfig,
                                         Clock,
                                         HW::ComBackend,
                                         Runtime,
                                         Can,
                                         I2CCo2,
                                         I2CClimate,
                                         I2CVoc,
                                         Dma,
                                         Spi>;
