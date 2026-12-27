#pragma once
#include "CanPacket.hpp"
#include "Chips.hpp"
#include "Frame.hpp"
#include "Supply.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/Bus.hpp>
#include <kvasir/Devices/I2C/Device.hpp>
#include <kvasir/Devices/I2C/Mux.hpp>
#include <kvasir/Devices/I2C/PowerRail.hpp>
#include <kvasir/Devices/I2C/chips/Tca9548a.hpp>
#include <span>
#include <tuple>
#include <utility>

namespace Frame {

/// Where a probe's sensor sits: a probe takes two channels of the bus's TCA9548A, because it
/// repeats its addresses, and its SHT30 - the one whose humidity is reported - is the 0x44.
struct SensorPlace {
    std::uint8_t channel{};   ///< relative to the probe's first channel
    std::uint8_t address{};
    bool         reportsHumidity{};
};

/// In the order of Spike::temperatures.
inline constexpr std::array<SensorPlace, sensorsPerSpike> spikeLayout{
  {{.channel = 0, .address = 0x4B},
   {.channel = 0, .address = 0x4A},
   {.channel = 1, .address = 0x4B},
   {.channel = 1, .address = 0x4A},
   {.channel = 1, .address = 0x44, .reportsHumidity = true}}
};

inline constexpr std::size_t spikesPerBus     = 2;
inline constexpr std::size_t channelsPerSpike = 2;
inline constexpr std::size_t sensorsPerBus    = spikesPerBus * sensorsPerSpike;

// What aglio makes of a packet with every reading there (checked against Packager::pack on the
// host). The fixed 192-byte buffer this firmware used to send from was too small for it: the
// frame asserted once more than 31 of its 36 sensors worked.
static_assert(Hive::CanPacket::maxFrameSize<Packet> == 210);

}   // namespace Frame

/// Three buses, two probes ("spikes") a bus, five sensors a probe. A bus carries a TCA9548A at
/// 0x70 and each bus has a supply of its own, which a PowerRail cycles when a part on it stops
/// answering.
template<typename Clock, typename... Buses>
struct SpikeManager {
    static_assert(sizeof...(Buses) * Frame::spikesPerBus == Frame::spikes,
                  "Frame::Data has a Spike for every probe of every bus");

    template<typename BusConfig>
    struct SpikeMux {
        using I2c    = typename BusConfig::I2c;
        using Switch = Kvasir::I2C::Device<I2c, Clock, Kvasir::I2C::Chips::Tca9548a>;

        template<std::uint8_t Channel, std::uint8_t Address>
        using Sensor = Kvasir::I2C::Device<I2c,
                                           Clock,
                                           Hive::Chips::ProbeSht,
                                           Kvasir::Engine::At<Address>,
                                           Kvasir::NoReset,
                                           Kvasir::I2C::MuxGate<Switch, Channel>>;

        /// The I-th sensor of the bus: the layout, once per probe.
        template<std::size_t I>
        using SensorAt = Sensor<static_cast<std::uint8_t>(
                                  Frame::spikeLayout[I % Frame::sensorsPerSpike].channel
                                  + Frame::channelsPerSpike * (I / Frame::sensorsPerSpike)),
                                Frame::spikeLayout[I % Frame::sensorsPerSpike].address>;

        template<typename Indices>
        struct MakeBus;

        template<std::size_t... Is>
        struct MakeBus<std::index_sequence<Is...>> {
            using type = Kvasir::I2C::Bus<I2c, Clock, Switch, SensorAt<Is>...>;
        };

        using Indices = std::make_index_sequence<Frame::sensorsPerBus>;
        using Bus     = typename MakeBus<Indices>::type;
        using Rail    = Kvasir::I2C::PowerRail<Clock, typename BusConfig::Vcc>;

        void turn() {
            // the queued master's own turn, before the parts' and also while the rail is off or settling
            // (PowerRail.hpp: it owns the in-flight request's timeout): it starts what was queued during a NAK's
            // settle (else it waits for the engine's 2 s in-flight timeout) and runs the transfer timeout, the
            // stuck-SDA recovery and the dead-bus watch. The main loop runs no Hook::MainLoop, where the master's
            // Extends would put it.
            I2c::turn();
            rail_.turn(bus_);
        }

        /// This bus's two probes into `spikes[0]` and `spikes[1]`.
        void fill(std::span<Frame::Spike,
                            Frame::spikesPerBus> spikes) {
            fill(spikes, Indices{});
        }

    private:
        template<std::size_t... Is>
        void fill(std::span<Frame::Spike,
                            Frame::spikesPerBus> spikes,
                  std::index_sequence<Is...>) {
            (read<Is>(spikes[Is / Frame::sensorsPerSpike]), ...);
        }

        template<std::size_t I>
        void read(Frame::Spike& spike) {
            namespace Units = Kvasir::Units;

            auto const& sensor = bus_.template get<SensorAt<I>>();
            if(!sensor.valid()) { return; }

            constexpr auto place  = Frame::spikeLayout[I % Frame::sensorsPerSpike];
            auto const&    sample = sensor.latest();
            spike.temperatures[I % Frame::sensorsPerSpike]
              = static_cast<float>(Units::celsius(sample.temperature));
            if constexpr(place.reportsHumidity) {
                spike.humidity = static_cast<float>(Units::in(sample.humidity, mp_units::percent));
            }
        }

        Bus  bus_{};
        Rail rail_{};
    };

    void turn() {
        std::apply([](auto&... mux) { (mux.turn(), ...); }, muxes_);
    }

    [[nodiscard]] Frame::Packet getPacket() {
        Frame::Packet packet{};
        packet.runtime
          = std::chrono::duration_cast<decltype(packet.runtime)>(Clock::now().time_since_epoch());

        std::size_t first{};
        auto const  fill = [&](auto& mux) {
            mux.fill(std::span{packet.data}.subspan(first).template first<Frame::spikesPerBus>());
            first += Frame::spikesPerBus;
        };
        std::apply([&](auto&... mux) { (fill(mux), ...); }, muxes_);

        return packet;
    }

private:
    std::tuple<SpikeMux<Buses>...> muxes_{};
};
