#pragma once

#include "logger.hpp"
#include "settings.hpp"

#include <cstdint>

namespace fixtb {

inline constexpr uint64_t kUpdateCheckIntervalSeconds = 7ULL * 24ULL * 60ULL * 60ULL; // 604800 s

// If checkForUpdates is enabled and >= 7 days have elapsed since lastUpdateCheckUnix,
// checks GitHub Releases on a detached background thread without blocking startup.
void StartWeeklyUpdateCheckAsync(const AppSettings& settingsSnapshot, BoundedLogger* logger = nullptr);

} // namespace fixtb
