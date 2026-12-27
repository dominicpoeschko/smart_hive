#include "ApplicationConfigFrame.hpp"
//

#include "MainImpl.hpp"
#include "SpikeManager.hpp"

#include <kvasir/StartUp/StartUp.hpp>

int main() {
    SpikeManager<Clock,
                 SensorBus<I2C1, HW::Pin::vcc1>,
                 SensorBus<I2C2, HW::Pin::vcc2>,
                 SensorBus<I2C3, HW::Pin::vcc3>>
      spikes{};
    mainImpl<Clock, Can, HW::Pin::led>(spikes);
}

template struct Kvasir::Startup::Start<Startup>;
