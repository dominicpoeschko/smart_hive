#pragma once
// The image's config header: what the libraries look up by uc_log::Tag::User - the log sink and the log clock, both
// complete. uc_log/uc_log.hpp includes it first (UC_LOG_CONFIG_HEADER, set by target_configure_kvasir for
// src/kvasir_config.hpp), so every TU that logs sees the same specialisations before any log line. Never include
// uc_log/uc_log.hpp here, directly or through another header (that is a named #error).

#include "chip/atsam_common/DebuggerPresent.hpp"
#include "uc_log/LogClock.hpp"
#include "uc_log/RttLog.hpp"

namespace uc_log {
// A record from an ISR is written with interrupts masked (IsrPolicy::MaskedRecord), so the
// SERCOMs at level 1 and CAN0 at level 3 can share one ISR buffer; Startup refuses that mix of
// levels otherwise.
template<>
struct ComBackend<uc_log::Tag::User>
  : public RttLog<Kvasir::Chip::DebuggerPresent, Rings<2048, 8192>, IsrPolicy::MaskedRecord> {};
}   // namespace uc_log

#include <kvasir/Log/SystickLogClock.hpp>

namespace HW {
inline constexpr auto clockSpeedValue = 120'000'000;

using SystickClock = Kvasir::Log::SystickLogClock<clockSpeedValue, 20>;
}   // namespace HW

namespace uc_log {
template<>
struct LogClock<uc_log::Tag::User> : public HW::SystickClock {};
}   // namespace uc_log
