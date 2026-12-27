#pragma once
#include "Adopt.hpp"
#include "CanPacket.hpp"

#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <optional>
#include <random>
#include <variant>

namespace Adopt {

/// The channel this node reports on, and what the coordinator's commands do to it. Free of the
/// hardware, so the static_asserts below are its test.
struct ChannelState {
    enum class Change : std::uint8_t { none, adopted, released, rejected };

    /// A channel is an 11-bit CAN id other than 0, which is the coordinator's "report now":
    /// above 0x7FF Kvasir::CAN::CanMessage::setId would silently send an extended frame.
    [[nodiscard]] static constexpr bool usable(std::uint32_t channel) {
        return channel >= 1 && channel <= 0x7FF;
    }

    [[nodiscard]] constexpr Change handle(SetChannel::Request const& command,
                                          DeviceId const&            own) {
        if(command.deviceId == own) {
            if(!usable(command.channel)) { return Change::rejected; }
            channel = command.channel;
            return Change::adopted;
        }
        // Somebody else was given the channel this node is on: it is no longer ours.
        return release(command.channel);
    }

    [[nodiscard]] constexpr Change handle(UnsetChannel::Request const& command,
                                          DeviceId const&) {
        return release(command.channel);
    }

    [[nodiscard]] constexpr Change handle(NeedAdoption::Request const&,
                                          DeviceId const&) {
        return Change::none;
    }

    [[nodiscard]] constexpr bool adopted() const { return channel.has_value(); }

    std::optional<std::uint32_t> channel;

private:
    [[nodiscard]] constexpr Change release(std::uint32_t released) {
        if(channel != released) { return Change::none; }
        channel.reset();
        return Change::released;
    }
};

namespace Detail {
    inline constexpr DeviceId me{std::byte{1}};
    inline constexpr DeviceId other{std::byte{2}};
    using Change = ChannelState::Change;

    static_assert([] {
        ChannelState s{};
        return s.handle(SetChannel::Request{me, 7}, me) == Change::adopted && s.channel == 7U;
    }());
    static_assert(
      [] {
          ChannelState s{};
          return s.handle(SetChannel::Request{other, 7}, me) == Change::none && !s.adopted();
      }(),
      "a channel for another node is not ours");
    static_assert(
      [] {
          ChannelState s{};
          (void)s.handle(SetChannel::Request{me, 7}, me);
          return s.handle(SetChannel::Request{other, 7}, me) == Change::released && !s.adopted();
      }(),
      "a node whose channel goes to another one is unadopted, not on id 0");
    static_assert([] {
        ChannelState s{};
        (void)s.handle(SetChannel::Request{me, 7}, me);
        return s.handle(UnsetChannel::Request{8}, me) == Change::none && s.adopted()
            && s.handle(UnsetChannel::Request{7}, me) == Change::released && !s.adopted();
    }());
    static_assert(
      [] {
          ChannelState s{};
          (void)s.handle(SetChannel::Request{me, 7}, me);
          return s.handle(SetChannel::Request{me, 0}, me) == Change::rejected
              && s.handle(SetChannel::Request{me, 0x800}, me) == Change::rejected
              && s.channel == 7U;
      }(),
      "id 0 and extended ids are refused and leave the channel as it was");
}   // namespace Detail

}   // namespace Adopt

// A SetChannel in the coordinator's RequestSet is 31 bytes: one less than the 32-byte buffer it
// used to be received into, whose trim fired one message early.
static_assert(Hive::CanPacket::maxFrameSize<Adopt::SetChannel::Request> + sizeof(std::uint8_t)
              == 31);

/// The node's side of adoption: listens to the coordinator, and while it has no channel asks
/// for one every 4 to 8 s on a random answer channel, so that nodes powered together do not
/// keep colliding.
template<typename Clock, typename Can, typename ID, typename Type>
struct Adoptee {
    Adoptee()
      : gen_{seed()}
      , nextRequest_{Clock::now() + pause()} {}

    void handler(Kvasir::CAN::CanMessage const& message) {
        if(message.id() != Adopt::coordinatorId) { return; }

        auto const commands = Hive::CanPacket::parse<Adopt::RequestSet>(message, recvBuffer_);
        if(!commands) { return; }

        using Change = Adopt::ChannelState::Change;
        auto const change
          = std::visit([&](auto const& command) { return state_.handle(command, ID{}()); },
                       *commands);
        switch(change) {
        case Change::none: break;
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access) // adopted: handle() has just set the channel
        case Change::adopted: UC_LOG_I("adopted: channel {}", *state_.channel); break;
        case Change::released:
            UC_LOG_W("channel taken away, asking for adoption again");
            nextRequest_ = Clock::now() + pause();
            break;
        case Change::rejected:
            UC_LOG_W("coordinator assigned a channel that is no standard CAN id, ignored");
            break;
        }
    }

    void turn() {
        if(adopted()) { return; }
        auto const now = Clock::now();
        if(now < nextRequest_) { return; }
        nextRequest_ = now + pause();

        Adopt::NeedAdoption::Request const request{.deviceId = ID{}(), .type = Type{}()};
        auto const                         id
          = Adopt::nodeId
          + std::uniform_int_distribution<std::uint32_t>{0, Adopt::numAnswerChannels - 1}(gen_);

        UC_LOG_D("asking for adoption on {}", id);
        if(!Hive::CanPacket::send<Can, Clock>(Adopt::RequestSet{request}, id)) {
            UC_LOG_W("adoption request not sent: CAN bus did not take it");
        }
    }

    [[nodiscard]] bool adopted() const { return state_.adopted(); }

    /// The CAN id to report on; empty while unadopted.
    [[nodiscard]] std::optional<std::uint32_t> channel() const { return state_.channel; }

private:
    /// The serial number makes the sequence this node's own; the tick count alone is nearly
    /// the same on every node that came up with the same supply.
    [[nodiscard]] static std::uint32_t seed() {
        auto const id = ID{}();
        static_assert(sizeof(id) % sizeof(std::uint32_t) == 0, "the id folds into whole words");
        auto s      = static_cast<std::uint32_t>(Clock::now().time_since_epoch().count());
        using Words = std::array<std::uint32_t, sizeof(id) / sizeof(std::uint32_t)>;
        for(auto const word : std::bit_cast<Words>(id)) { s ^= word; }
        return s;
    }

    [[nodiscard]] std::chrono::milliseconds pause() {
        return std::chrono::milliseconds{
          std::uniform_int_distribution<std::uint32_t>{4000, 8000}
          (gen_)
        };
    }

    std::ranlux24                                     gen_;
    Hive::CanPacket::ReceiveBuffer<Adopt::RequestSet> recvBuffer_;
    Adopt::ChannelState                               state_{};
    typename Clock::time_point                        nextRequest_;
};
