#include "ApplicationConfigScale.hpp"
//

#include "MainImpl.hpp"
#include "ScaleSensorManager.hpp"

#include <kvasir/StartUp/StartUp.hpp>

int main() {
    // The SCD40's supply is the one that is on with its pin low.
    ScaleSensorManager<Clock,
                       Can,
                       SensorBus<I2CCo2, HW::Pin::VccCo2, Polarity::activeLow>,
                       SensorBus<I2CClimate, HW::Pin::VccClimate>,
                       SensorBus<I2CVoc, HW::Pin::VccVoc>,
                       Spi,
                       HW::Pin::cs,
                       ID>
      sensors{};
    mainImpl<Clock, Can, HW::Pin::led>(sensors);
}

template struct Kvasir::Startup::Start<Startup>;
