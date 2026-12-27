#pragma once

#include "HWConfigFrame.hpp"
#include "chip/atsam_common/CAN.hpp"
#include "chip/atsam_common/Sercom_I2CQueued.hpp"
///
#include <kvasir/Runtime/Standard.hpp>
#include <kvasir/StartUp/StartUp.hpp>

using Clock = HW::SystickClock;
// the fault handler, the stack protector, a boot-loop guard and the boot report (kvasir/Runtime/Standard.hpp)
using Runtime = Kvasir::Runtime::Standard<Clock>;

// Eleven devices a bus (the switch and ten sensors), and the engine keeps at most one request
// per device in flight. 16 bytes hold its completion callback.
using I2C1 = Kvasir::Sercom::I2C::I2CBehaviorQueued<HW::I2C1Config, Clock, 12, 16>;
using I2C2 = Kvasir::Sercom::I2C::I2CBehaviorQueued<HW::I2C2Config, Clock, 12, 16>;
using I2C3 = Kvasir::Sercom::I2C::I2CBehaviorQueued<HW::I2C3Config, Clock, 12, 16>;

using Can = Kvasir::CAN::CANBehavior<HW::CANConfig, Clock>;

using Startup = Kvasir::Startup::
  Startup<HW::ClockSettings, HW::PinConfig, Clock, HW::ComBackend, Runtime, Can, I2C1, I2C2, I2C3>;
