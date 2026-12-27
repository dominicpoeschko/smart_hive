#pragma once
#include "Adoptee.hpp"
#include "CanPacket.hpp"
#include "Common.hpp"

#include <chrono>
#include <concepts>
#include <cstdint>
#include <kvasir/Util/using_literals.hpp>

/// What MainImpl drives: something that is given time and makes the board's packet.
template<typename T>
concept SensorManager = requires(T& manager) {
    manager.turn();
    { manager.getPacket() };
};

/// A manager with a CAN protocol of its own (the scale's calibration) names the ids it wants
/// through the acceptance filter and gets their messages.
template<typename T>
concept CanListener = requires(T& manager, Kvasir::CAN::CanMessage const& message) {
    manager.handler(message);
    { T::canIds[0] } -> std::convertible_to<std::uint32_t>;
};

/// Id 0 is the coordinator's: any message on it makes every adopted node report.
inline constexpr std::uint32_t broadcastId = 0;

/// A node that has been without a channel for this long resets and tries from the beginning:
/// the bus, the transceiver or this node may be what is stuck. (It used to be counted from the
/// start, which made losing the channel after the first minute an immediate reset.)
inline constexpr auto adoptionTimeout = 1min;

/// The LED: blinking at 1 Hz while unadopted. Adopted, it is the coordinator's - a message
/// with data on id 0 flashes it, an empty one puts it out - and it changes every 20 s otherwise.
template<typename Clock, typename Pin>
struct Blinker {
    void handler(Kvasir::CAN::CanMessage const& message) {
        if(message.id() != broadcastId) { return; }
        if(message.size() != 0) {
            show(true, 25ms);
        } else {
            show(false, 20s);
        }
    }

    void turn(bool adopted) {
        if(Clock::now() < next_) { return; }
        show(!on_, adopted ? std::chrono::milliseconds{20s} : std::chrono::milliseconds{500ms});
    }

private:
    void show(bool                      on,
              std::chrono::milliseconds hold) {
        if(on) {
            apply(set(Pin{}));
        } else {
            apply(clear(Pin{}));
        }
        on_   = on;
        next_ = Clock::now() + hold;
    }

    typename Clock::time_point next_{};
    bool                       on_{};
};

template<typename Clock,
         typename Can,
         typename Led,
         SensorManager Manager>
[[noreturn]] void mainImpl(Manager& manager) {
    // the boot report (version, reset cause, a restart after a jump, the fault or panic the run before ended in) came
    // from Boot::Report before main

    // Every acceptance filter in one place; HW::CANConfig<N> has to have as many.
    std::uint8_t filter{};
    Can::setFilter(filter++, broadcastId);
    Can::setFilter(filter++, Adopt::coordinatorId);
    if constexpr(CanListener<Manager>) {
        for(std::uint32_t const id : Manager::canIds) { Can::setFilter(filter++, id); }
    }

    Adoptee<Clock, Can, ID, ProductType> adoptee{};
    Blinker<Clock, Led>                  blinker{};

    auto const report = [&] {
        auto const channel = adoptee.channel();
        if(!channel) { return; }
        auto const packet = manager.getPacket();
        UC_LOG_T("sending on {}\n{}", *channel, packet);
        if(!Hive::CanPacket::send<Can, Clock>(packet, *channel)) {
            UC_LOG_W("report not sent: CAN bus did not take it");
        }
    };

    auto unadoptedSince = Clock::now();
    Watchdog::arm();

    while(true) {
        Watchdog::feed();

        if(auto const message = Can::recv(); message) {
            if(message->id() == broadcastId) { report(); }

            blinker.handler(*message);
            adoptee.handler(*message);
            if constexpr(CanListener<Manager>) { manager.handler(*message); }
        }

        if(adoptee.adopted()) {
            unadoptedSince = Clock::now();
        } else if(Clock::now() > unadoptedSince + adoptionTimeout) {
            UC_LOG_W("not adopted within {}, resetting", adoptionTimeout);
            Runtime::Guard::
              plannedReset();   // a reset on purpose: the boot guard does not count it
            Kvasir::Chip::reboot();
        }

        blinker.turn(adoptee.adopted());
        adoptee.turn();
        manager.turn();
        Runtime::StackProtector::turn();
        Runtime::Guard::turn();   // the boot guard: a run this long is healthy
    }
}
