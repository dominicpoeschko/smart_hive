#pragma once
#include "Calib.hpp"
#include "CanPacket.hpp"
#include "Chips.hpp"
#include "Mean.hpp"
#include "Scale.hpp"
#include "Supply.hpp"

#include <algorithm>
#include <array>
#include <chip/atsam_common/NVMCTRL.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/Engine/DeviceSet.hpp>
#include <kvasir/Devices/I2C/Bus.hpp>
#include <kvasir/Devices/I2C/Device.hpp>
#include <kvasir/Devices/I2C/PowerRail.hpp>
#include <kvasir/Devices/I2C/chips/Scd4x.hpp>
#include <kvasir/Devices/SPI/chips/Ad7124.hpp>
#include <kvasir/Runtime/CellStore.hpp>
#include <kvasir/Util/using_literals.hpp>
#include <limits>
#include <optional>
#include <ranges>
#include <variant>

/// The four load cells as differential channels AIN1/AIN0 .. AIN7/AIN6: bipolar, reference and
/// input buffers, gain 128, sinc4 with FS = 60, full power, and the bridge excitation switched
/// through PDSW. The static_asserts are the register values the hand-written driver this
/// replaces wrote (its four setups were the same one four times; the driver uses setup 0 for
/// every channel).
///
/// What is new with the driver: at a gain above 1 it runs the AD7124's internal full-scale and
/// zero-scale calibration at every bring-up, which the old one never did. Codes therefore sit
/// on a slightly different offset and scale than the ones a stored calibration was taken with.
struct AdcConfig : Kvasir::SPI::Ad7124Defaults {
    static constexpr std::array<Kvasir::SPI::Ad7124Channel, Scale::loadCells> channels{
      {{.positive = 1, .negative = 0},
       {.positive = 3, .negative = 2},
       {.positive = 5, .negative = 4},
       {.positive = 7, .negative = 6}}
    };
    static constexpr Kvasir::SPI::Ad7124Polarity polarity = Kvasir::SPI::Ad7124Polarity::bipolar;
    static constexpr Kvasir::SPI::Ad7124Gain     gain     = Kvasir::SPI::Ad7124Gain::x128;
    static constexpr Kvasir::SPI::Ad7124Buffers  referenceBuffers = Kvasir::SPI::Ad7124Buffers::on;
    static constexpr Kvasir::SPI::Ad7124Buffers  inputBuffers     = Kvasir::SPI::Ad7124Buffers::on;
    static constexpr Kvasir::SPI::Ad7124Filter   filter       = Kvasir::SPI::Ad7124Filter::sinc4;
    static constexpr std::uint16_t               filterSelect = 60;
    static constexpr Kvasir::SPI::Ad7124Power    power        = Kvasir::SPI::Ad7124Power::full;
    static constexpr Kvasir::SPI::Ad7124PowerSwitch powerSwitch
      = Kvasir::SPI::Ad7124PowerSwitch::closed;

    static constexpr auto startupDelay = 50ms;
};

namespace AdcConfigCheck {
using namespace Kvasir::SPI;
static_assert(Ad7124Detail::configValue(AdcConfig::polarity,
                                        AdcConfig::referenceBuffers,
                                        AdcConfig::inputBuffers,
                                        AdcConfig::reference,
                                        AdcConfig::gain)
                == 0x09E7,
              "CONFIG_0: bipolar, reference and input buffers on, gain 128");
static_assert(Ad7124Detail::filterValue(AdcConfig::filter,
                                        AdcConfig::reject60Hz,
                                        AdcConfig::postFilter,
                                        AdcConfig::filterSelect)
                == 0x00003C,
              "FILTER_0: sinc4, FS = 60");
static_assert(Ad7124Detail::adcControlValue(AdcConfig::power,
                                            AdcConfig::reference)
                == 0x0480,
              "ADC_CONTROL: DATA_STATUS, full power, continuous conversion");
static_assert(Ad7124Detail::ioControl1Value(AdcConfig::powerSwitch) == 0x008000,
              "IO_CONTROL_1: PDSW closed");
static_assert(Ad7124Detail::channelValue(AdcConfig::channels[0]) == 0x8020,
              "CHANNEL_0: enabled, setup 0, AIN1/AIN0");
}   // namespace AdcConfigCheck

/// What the flash keeps: a factor per load cell, 1 until a calibration was stored.
struct CalibrationData {
    Calib::Factors calib{1.0F, 1.0F, 1.0F, 1.0F};

    bool operator==(CalibrationData const&) const = default;

    /// A factor that is not a finite number would make every weight NaN, and the flash would
    /// keep it.
    [[nodiscard]] static constexpr bool usable(Calib::Factors const& factors) {
        // NaN fails every comparison, the infinities fail one; std::isfinite is not constexpr
        // in this libc++.
        return std::ranges::all_of(factors, [](float f) {
            return f >= std::numeric_limits<float>::lowest()
                && f <= std::numeric_limits<float>::max();
        });
    }
};

static_assert(CalibrationData::usable({1.0F,
                                       -2.5F,
                                       0.0F,
                                       1e-6F}));
static_assert(!CalibrationData::usable({1.0F,
                                        std::numeric_limits<float>::quiet_NaN(),
                                        1.0F,
                                        1.0F})
                && !CalibrationData::usable({std::numeric_limits<float>::infinity(),
                                             1.0F,
                                             1.0F,
                                             1.0F}),
              "NaN and infinity are refused");

// What aglio makes of a packet with every reading there (checked against Packager::pack on the
// host).
static_assert(Hive::CanPacket::maxFrameSize<Scale::Packet> == 64);

/// The CO2 bus carries the SCD40, the climate bus the SHT30 and the BMP384, the VOC bus the
/// SGP40, which is measured with the SHT30's temperature and humidity. Each bus has a supply
/// of its own, which a PowerRail cycles when a part on it stops answering. The four load cells
/// are on the AD7124.
template<typename Clock,
         typename Can,
         typename Co2Bus,
         typename ClimateBus,
         typename VocBus,
         typename SPI,
         typename CS,
         typename ID>
struct ScaleSensorManager {
    /// What MainImpl opens the CAN acceptance filter for, and hands to handler(message).
    static constexpr std::array<std::uint32_t, 1> canIds{Calib::coordinatorId};

    void handler(Kvasir::CAN::CanMessage const& message) {
        if(message.id() != Calib::coordinatorId) { return; }
        auto const request = Hive::CanPacket::parse<Calib::RequestSet>(message, recvBuffer_);
        if(request) {
            std::visit([&](auto const& r) { handle(r); }, *request);
        }
    }

    void turn() {
        if(auto const now = Clock::now(); now >= nextVocRequest_) {
            nextVocRequest_ = now + 1s;
            requestVoc();
        }

        // the queued masters' own turns, before the parts' and also while a rail is off or settling (PowerRail.hpp:
        // they own the in-flight request's timeout): they start what was queued during a NAK's settle (else it waits
        // for the engine's 2 s in-flight timeout) and run the transfer timeout, the stuck-SDA recovery and the dead-bus
        // watch. The main loop runs no Hook::MainLoop, where the masters' Extends would put them.
        Co2Bus::I2c::turn();
        ClimateBus::I2c::turn();
        VocBus::I2c::turn();
        co2Rail_.turn(co2Bus_(), buses_.engineStep());
        climateRail_.turn(climateBus_(), buses_.engineStep());
        vocRail_.turn(vocBus_(), buses_.engineStep());

        SPI::turn();
        adc_.turn();
        if(auto const conversion = adc_.nextConversion()) {
            if(conversion->channel < weights_.size()) {
                rawWeights_[conversion->channel] = conversion->code;
                weights_[conversion->channel].push(conversion->code);
            }
        }
        // a calibration the NVM controller refused, retried (the main loop runs no Hook::MainLoop)
        CalibEeprom::turn();
    }

    [[nodiscard]] Scale::Packet getPacket() {
        namespace Units = Kvasir::Units;

        Scale::Packet packet{};
        packet.runtime
          = std::chrono::duration_cast<decltype(packet.runtime)>(Clock::now().time_since_epoch());

        auto& data = packet.data;
        if(auto const& sht = climateBus_().template get<Sht30>(); sht.valid()) {
            data.temperature = static_cast<float>(Units::celsius(sht.latest().temperature));
            data.humidity = static_cast<float>(Units::in(sht.latest().humidity, mp_units::percent));
        }
        if(auto const& bmp = climateBus_().template get<Bmp384>(); bmp.valid()) {
            data.pressure
              = static_cast<float>(Units::in(bmp.latest().pressure, mp_units::si::pascal));
        }
        if(auto const& scd = co2Bus_().template get<Scd40>(); scd.valid()) {
            data.co2 = static_cast<float>(Units::value(scd.latest().co2));
        }
        if(auto const& sgp = vocBus_().template get<Sgp40>(); sgp.valid()) {
            data.voc = static_cast<float>(sgp.latest().ticks);
        }

        data.rawWeights = rawWeights_;
        data.weight     = weight();

        return packet;
    }

private:
    using Scd40  = Kvasir::I2C::Device<typename Co2Bus::I2c, Clock, Kvasir::I2C::Chips::Scd4x>;
    using Sht30  = Kvasir::I2C::Device<typename ClimateBus::I2c, Clock, Kvasir::I2C::Chips::Sht3x>;
    using Bmp384 = Kvasir::I2C::Device<typename ClimateBus::I2c, Clock, Hive::Chips::Bmp384>;
    using Sgp40  = Kvasir::I2C::Device<typename VocBus::I2c, Clock, Hive::Chips::Sgp40Compensated>;

    using Adc = Kvasir::SPI::Ad7124<SPI, Clock, CS, AdcConfig>;
    /// The calibration: a CellStore in the last two 8 KiB NVM blocks (the erase unit, D5x/E5x
    /// DS60001507 25.6.2) of the 256 KiB main array, 0x3C000-0x3FFFF, which linker/app.ld keeps
    /// out of the image. The SmartEEPROM would take the end of the main array, but only with
    /// SEESTAT.SBLK > 0 (fuse default 0, Table 9-2; 25.6.2). A cell survives a power cut at any
    /// moment; until one is stored the factors read 1 (CalibrationData{}).
    using CalibRegion = Kvasir::Nvm::Region<0x4'0000U - 2 * Kvasir::Nvm::Flash::rowSize, 2>;
    using CalibStore  = Kvasir::Flash::CellStore<CalibRegion, CalibrationData>;
    using CalibEeprom = Kvasir::Flash::CellEeprom<CalibStore, Clock>;

    /// The calibrated sum of the four means, once every one of them has a full window.
    [[nodiscard]] std::optional<float> weight() const {
        float sum{};
        for(auto const& [mean, factor] : std::views::zip(weights_, CalibEeprom::value().calib)) {
            auto const code = mean.value();
            if(!code) { return std::nullopt; }
            sum += static_cast<float>(*code) * factor;
        }
        return sum;
    }

    void handle(Calib::SetCalib::Request const& command) {
        if(command.deviceId != ID{}()) { return; }
        if(!CalibrationData::usable(command.calib)) {
            UC_LOG_W("calibration refused: a factor is not a finite number");
            return;
        }
        // CellStore compares with the newest cell and writes nothing when it is unchanged.
        CalibEeprom::value().calib = command.calib;
        CalibEeprom::writeValue();
        UC_LOG_I("calibration stored: {}", command.calib);
    }

    void handle(Calib::GetCalib::Request const& command) {
        if(command.deviceId != ID{}()) { return; }
        Calib::ResponseSet const response{Calib::GetCalib::Response{CalibEeprom::value().calib}};
        if(!Hive::CanPacket::send<Can, Clock>(response, Calib::nodeId)) {
            UC_LOG_W("calibration not sent: CAN bus did not take it");
        }
    }

    /// Once a second, with the SHT30's latest reading, or the SGP40's defaults while there is
    /// none.
    void requestVoc() {
        namespace Units = Kvasir::Units;
        using Raw       = Hive::Chips::Sgp40Compensated::Raw;

        Raw::Request request{};
        if(auto const& sht = climateBus_().template get<Sht30>(); sht.valid()) {
            request = Raw::Request::from(Units::value(sht.latest().temperature),
                                         Units::value(sht.latest().humidity));
        }
        vocBus_().template get<Sgp40>().template request<Raw>(request);
    }

    using Co2BusT     = Kvasir::I2C::Bus<typename Co2Bus::I2c, Clock, Scd40>;
    using ClimateBusT = Kvasir::I2C::Bus<typename ClimateBus::I2c, Clock, Sht30, Bmp384>;
    using VocBusT     = Kvasir::I2C::Bus<typename VocBus::I2c, Clock, Sgp40>;

    /// The three I2C blocks as one device set: one engine and one copy of each chip's code for
    /// all of them (kvasir_devices DeviceSet.hpp); each Bus is run by its PowerRail.
    Kvasir::Engine::DeviceSet<Co2BusT, ClimateBusT, VocBusT> buses_{};

    Co2BusT& co2Bus_() { return buses_.template get<Co2BusT>(); }

    ClimateBusT& climateBus_() { return buses_.template get<ClimateBusT>(); }

    VocBusT& vocBus_() { return buses_.template get<VocBusT>(); }

    Kvasir::I2C::PowerRail<Clock, typename Co2Bus::Vcc>     co2Rail_{};
    Kvasir::I2C::PowerRail<Clock, typename ClimateBus::Vcc> climateRail_{};
    Kvasir::I2C::PowerRail<Clock, typename VocBus::Vcc>     vocRail_{};

    Adc adc_{};

    /// About 25 s of each cell at the rate the sequence comes round, as before.
    std::array<WindowMean<512>, Scale::loadCells> weights_{};
    std::array<std::int32_t, Scale::loadCells>    rawWeights_{};

    Hive::CanPacket::ReceiveBuffer<Calib::RequestSet> recvBuffer_;
    typename Clock::time_point                        nextVocRequest_{};
};
