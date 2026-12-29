// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <chrono>
#include <cstdint>
#include <limits>

namespace entrynav_lab {

// Semantic guidance for the offline cluster mock. Call from one owner thread.
class ClusterNavigation {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    enum class Maneuver { None, Straight, Left, Right, UTurn };
    enum class State { Idle, Active, Recalculating };
    enum class Display { Idle, Guidance, Warning };

    struct EventKey {
        std::uint64_t projection;
        std::uint64_t route;
        std::uint64_t sequence;
    };

    struct Snapshot {
        State state;
        Display display;
        Maneuver maneuver;
        std::uint32_t distanceMeters;
        bool hasDistance;
    };

    static constexpr std::uint32_t maxDistanceMeters() { return 100000; }

    // A new projection owns subsequent events. Zero means no token is available.
    std::uint64_t connectProjection() {
        if (projection_ == std::numeric_limits<std::uint64_t>::max()) return 0;
        connected_ = true;
        route_ = 0;
        state_ = State::Idle;
        clearCue();
        return ++projection_;
    }

    bool projectionDisconnected(std::uint64_t projection) {
        if (!connected_ || projection != projection_) return false;
        connected_ = false;
        state_ = State::Idle;
        clearCue();
        return true;
    }

    // Route IDs increase within a projection. Start with no cue until an update.
    bool start(EventKey key) {
        if (!connected_ || key.projection != projection_ || key.route <= route_ || key.sequence == 0)
            return false;
        route_ = key.route;
        sequence_ = key.sequence;
        state_ = State::Active;
        clearCue();
        return true;
    }

    bool update(EventKey key, Maneuver maneuver, std::uint32_t distanceMeters, TimePoint now) {
        return distanceMeters <= maxDistanceMeters() && updateCue(key, maneuver, now, true, distanceMeters);
    }

    bool updateManeuver(EventKey key, Maneuver maneuver, TimePoint now) {
        return updateCue(key, maneuver, now, false, 0);
    }

    bool recalculating(EventKey key) {
        if (!accepts(key)) return false;
        sequence_ = key.sequence;
        state_ = State::Recalculating;
        clearCue();
        return true;
    }

    bool invalidateCue(EventKey key) {
        if (!accepts(key)) return false;
        sequence_ = key.sequence;
        clearCue();
        return true;
    }

    bool stop(EventKey key) {
        if (!accepts(key)) return false;
        sequence_ = key.sequence;
        state_ = State::Idle;
        clearCue();
        return true;
    }

    void setWarning(bool active) { warning_ = active; }

    Snapshot snapshot(TimePoint now) const {
        if (warning_) return {state_, Display::Warning, Maneuver::None, 0, false};
        if (maneuver_ != Maneuver::None && cueIsFresh(now))
            return {state_, Display::Guidance, maneuver_, distanceMeters_, hasDistance_};
        return {state_, Display::Idle, Maneuver::None, 0, false};
    }

private:
    bool accepts(EventKey key) const {
        return connected_ && key.projection == projection_ && state_ != State::Idle &&
               key.route == route_ && key.sequence > sequence_;
    }

    bool updateCue(EventKey key, Maneuver maneuver, TimePoint now, bool hasDistance, std::uint32_t distanceMeters) {
        if (!accepts(key) || maneuver < Maneuver::Straight || maneuver > Maneuver::UTurn || now < cueAt_)
            return false;
        sequence_ = key.sequence;
        state_ = State::Active;
        maneuver_ = maneuver;
        hasDistance_ = hasDistance;
        distanceMeters_ = distanceMeters;
        cueAt_ = now;
        return true;
    }

    bool cueIsFresh(TimePoint now) const {
        const auto ttl = std::chrono::seconds(5);
        // Compare using a cutoff to keep arithmetic in range even at clock extremes.
        return now >= cueAt_ && (now < TimePoint::min() + ttl || cueAt_ > now - ttl);
    }

    void clearCue() {
        maneuver_ = Maneuver::None;
        hasDistance_ = false;
        distanceMeters_ = 0;
    }

    std::uint64_t projection_ = 0;
    std::uint64_t route_ = 0;
    std::uint64_t sequence_ = 0;
    State state_ = State::Idle;
    Maneuver maneuver_ = Maneuver::None;
    std::uint32_t distanceMeters_ = 0;
    TimePoint cueAt_ = TimePoint::min();
    bool connected_ = false;
    bool warning_ = false;
    bool hasDistance_ = false;
};

} // namespace entrynav_lab
