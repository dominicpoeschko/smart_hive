#pragma once
// Packets over CAN: a value is serialized and framed by aglio (start marker, length, header
// CRC, body, CRC-16) and the frame is cut into CAN messages of up to eight bytes on one id.
// Nothing in the SDK does this any more; the header left it with the CAN bootloader.

#include <aglio/packager.hpp>
#include <aglio/serializer.hpp>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <kvasir/Util/StaticString.hpp>
#include <kvasir/Util/StaticVector.hpp>
#include <optional>
#include <span>
#include <tuple>
#include <type_traits>
#include <variant>

namespace Hive::CanPacket {

/// The DMAC's CRC-16 (chip/atsam_common/DMAC.hpp), over the frame's body.
struct Crc {
    using type = std::uint16_t;

    static type calc(std::span<std::byte const> data) {
        return Kvasir::DmaCrc::calcCrc<Kvasir::DmaCrc::CrcType::crc16>(data.begin(), data.end());
    }
};

using Packager = aglio::Packager<aglio::CrcConfig<Crc>>;
using Size_t   = std::uint16_t;   ///< aglio::CrcConfig's length type

/// How long a transmission may wait for room in the TX FIFO before it is given up. The longest
/// frame here is 27 messages, some 130 bits each with stuffing: about 7 ms at the 500 kbit/s of
/// HW::CANConfig on an idle bus. Without an acknowledging node, or in bus-off, the FIFO never
/// drains at all.
inline constexpr std::chrono::milliseconds sendTimeout{100};

namespace Detail {
    template<typename T>
    inline constexpr bool isOptional = false;
    template<typename T>
    inline constexpr bool isOptional<std::optional<T>> = true;

    template<typename T>
    inline constexpr bool isVariant = false;
    template<typename... Ts>
    inline constexpr bool isVariant<std::variant<Ts...>> = true;

    template<typename T>
    inline constexpr bool isStaticString = false;
    template<std::size_t N>
    inline constexpr bool isStaticString<Kvasir::StaticString<N>> = true;

    template<typename T>
    inline constexpr bool isStdArray = false;
    template<typename T, std::size_t N>
    inline constexpr bool isStdArray<std::array<T, N>> = true;

    /// The most bytes aglio's serializer writes for a T: every optional engaged, the largest
    /// alternative of a variant, a string at its capacity. It follows aglio/serializer.hpp -
    /// an optional is a bool and the value, a variant a one-byte index and the alternative, a
    /// range (std::array too) a Size_t count and the elements, an aggregate its members.
    template<typename T>
    consteval std::size_t maxBodySize() {
        if constexpr(isOptional<T>) {
            return sizeof(bool) + maxBodySize<typename T::value_type>();
        } else if constexpr(isVariant<T>) {
            static_assert(std::variant_size_v<T> <= 255, "aglio widens the index above 255");
            return []<std::size_t... Is>(std::index_sequence<Is...>) {
                return sizeof(std::uint8_t)
                     + std::max({maxBodySize<std::variant_alternative_t<Is, T>>()...});
            }(std::make_index_sequence<std::variant_size_v<T>>{});
        } else if constexpr(isStaticString<T>) {
            return sizeof(Size_t) + T{}.max_size();
        } else if constexpr(isStdArray<T>) {
            return sizeof(Size_t) + std::tuple_size_v<T> * maxBodySize<typename T::value_type>();
        } else if constexpr(aglio::HasFixedSerializedSize<T, Size_t>) {
            return aglio::SerializedSize<T, Size_t>::value;
        } else {
            using Tie = decltype(glz::to_tie(std::declval<T&>()));
            return []<std::size_t... Is>(std::index_sequence<Is...>) {
                using std::get;
                return (maxBodySize<std::remove_cvref_t<decltype(get<Is>(std::declval<Tie>()))>>()
                        + ... + std::size_t{0});
            }(std::make_index_sequence<glz::reflect<T>::size>{});
        }
    }
}   // namespace Detail

/// Start marker, length and header CRC in front of the body, the body's CRC behind it.
inline constexpr std::size_t frameOverhead
  = sizeof(std::uint16_t) + sizeof(Size_t) + sizeof(Crc::type) + sizeof(Crc::type);

/// The longest frame a T makes; what a buffer for one has to hold.
template<typename T>
inline constexpr std::size_t maxFrameSize = Detail::maxBodySize<T>() + frameOverhead;

/// Room for one frame and one more CAN message: parse() appends before it looks.
template<typename T>
using ReceiveBuffer = Kvasir::StaticVector<std::byte, maxFrameSize<T> + 8>;

/// Appends a CAN message's bytes and returns the value once a whole, valid frame is there. A
/// buffer that cannot take the message loses its oldest bytes, which is how a stream that lost
/// a message gets back in step.
template<typename T,
         typename Message,
         typename Buffer>
[[nodiscard]] std::optional<T> parse(Message const& message,
                                     Buffer&        buffer) {
    auto const incoming = static_cast<std::size_t>(message.size());
    if(buffer.capacity() < buffer.size() + incoming) {
        auto const drop = std::min<std::size_t>(buffer.size(), incoming);
        buffer.erase(buffer.begin(), std::next(buffer.begin(), static_cast<std::ptrdiff_t>(drop)));
    }

    std::copy_n(message.begin(), incoming, std::back_inserter(buffer));

    // aglio reports how much of the buffer the frame (and whatever preceded it) took and
    // leaves the erasing to the caller.
    T          value{};
    auto const result = Packager::unpack(buffer, value);
    if(!result) { return std::nullopt; }
    buffer.erase(buffer.begin(),
                 std::next(buffer.begin(), static_cast<std::ptrdiff_t>(result->consumed)));
    return value;
}

/// Serializes `value` and sends it on `id`. False when the bus did not take it within
/// SendTimeout; what was sent until then is a torn frame the receiver's CRC rejects.
template<typename Can,
         typename Clock,
         typename T>
[[nodiscard]] bool send(T const&      value,
                        std::uint32_t id) {
    Kvasir::StaticVector<std::byte, maxFrameSize<T>> frame{};

    // MaxFrameSize is the bound, so this does not fail; it is checked all the same because a
    // serializer that changes under it would otherwise send garbage.
    if(!Packager::pack(frame, value)) { return false; }

    auto const deadline = Clock::now() + sendTimeout;
    auto       it       = frame.begin();
    while(it != frame.end()) {
        typename Can::CanMessage message{};
        message.setId(id);
        auto const n = std::min<std::ptrdiff_t>(std::distance(it, frame.end()), 8);
        std::copy_n(it, n, message.data.begin());
        message.setSize(static_cast<std::uint8_t>(n));
        if(Can::send(message)) {
            std::advance(it, n);
        } else if(Clock::now() >= deadline) {
            return false;
        }
    }
    return true;
}

}   // namespace Hive::CanPacket
