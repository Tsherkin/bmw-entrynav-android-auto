// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "cluster_navigation.hpp"

#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/wire_format_lite.h>

#include <cstddef>
#include <cstdint>
#include <limits>

namespace entrynav_lab {

enum class ClusterWireProfile { Disabled, LegacyTurn };

// Maps one offline wire fixture to semantic navigation. The owner gates input
// by channel and focus and keeps this adapter for the life of its projection.
class ClusterNavigationWire {
public:
    static constexpr std::size_t maxBodyBytes = 512;

    static constexpr std::size_t maxBodyBytesFor(ClusterWireProfile profile) {
        return profile == ClusterWireProfile::LegacyTurn ? maxBodyBytes : 0;
    }

    ClusterNavigationWire(ClusterNavigation& navigation, std::uint64_t projection,
                          ClusterWireProfile profile = ClusterWireProfile::LegacyTurn)
        : navigation_(navigation), projection_(projection), profile_(profile) {}

    bool receive(std::uint16_t id, const std::uint8_t* bytes, std::size_t size,
                 ClusterNavigation::TimePoint now) {
        if (profile_ != ClusterWireProfile::LegacyTurn) return false;
        switch (id) {
        case 0x8003: return receiveState(bytes, size);
        case 0x8004: return receiveTurn(bytes, size, now);
        default: return false;
        }
    }

    void reset() {
        if (!routeActive_) return;
        navigation_.stop(nextEvent());
        routeActive_ = false;
    }

private:
    enum class NavState : std::uint64_t { Unavailable = 0, Active = 1, Inactive = 2, Rerouting = 3 };
    using Maneuver = ClusterNavigation::Maneuver;
    using CodedInput = google::protobuf::io::CodedInputStream;
    using WireFormat = google::protobuf::internal::WireFormatLite;

    static bool readVarint(CodedInput& input, const std::uint8_t* bytes, std::uint64_t& value) {
        const int start = input.CurrentPosition();
        if (!input.ReadVarint64(&value)) return false;
        const int end = input.CurrentPosition();
        const auto width = static_cast<std::size_t>(end - start);
        // This fixture uses canonical varints. The runtime can truncate overflow.
        return width == google::protobuf::io::CodedOutputStream::VarintSize64(value) &&
               (width != 10 || bytes[end - 1] <= 1);
    }

    static bool skipField(CodedInput& input, const std::uint8_t* bytes, WireFormat::WireType type) {
        std::uint64_t value = 0;
        switch (type) {
        case WireFormat::WIRETYPE_VARINT: return readVarint(input, bytes, value);
        case WireFormat::WIRETYPE_FIXED64: return input.Skip(8);
        case WireFormat::WIRETYPE_LENGTH_DELIMITED:
            return readVarint(input, bytes, value) && value <= maxBodyBytes &&
                   input.Skip(static_cast<int>(value));
        case WireFormat::WIRETYPE_FIXED32: return input.Skip(4);
        default: return false;
        }
    }

    // Require each expected varint explicitly. Unknown scalar fields can be skipped.
    static bool readFields(const std::uint8_t* bytes, std::size_t size,
                           int firstField, std::uint64_t& first,
                           int secondField, std::uint64_t& second) {
        if (!bytes || size == 0 || size > maxBodyBytes) return false;
        const int length = static_cast<int>(size);
        CodedInput input(bytes, length);
        bool firstPresent = false;
        bool secondPresent = false;
        while (input.CurrentPosition() < length) {
            std::uint64_t rawTag = 0;
            if (!readVarint(input, bytes, rawTag) || rawTag > std::numeric_limits<std::uint32_t>::max())
                return false;
            const auto tag = static_cast<std::uint32_t>(rawTag);
            const auto field = WireFormat::GetTagFieldNumber(tag);
            const auto type = WireFormat::GetTagWireType(tag);
            if (field == 0) return false;

            if (field == firstField || field == secondField) {
                bool& present = field == firstField ? firstPresent : secondPresent;
                auto& value = field == firstField ? first : second;
                if (present || type != WireFormat::WIRETYPE_VARINT || !readVarint(input, bytes, value))
                    return false;
                present = true;
            } else if (!skipField(input, bytes, type)) {
                return false;
            }
        }
        return firstPresent && (secondField == 0 || secondPresent);
    }

    bool receiveState(const std::uint8_t* bytes, std::size_t size) {
        std::uint64_t value = 0;
        std::uint64_t unused = 0;
        if (!readFields(bytes, size, 1, value, 0, unused) ||
            value > static_cast<std::uint64_t>(NavState::Rerouting)) {
            invalidateCue();
            return false;
        }

        switch (static_cast<NavState>(value)) {
        case NavState::Unavailable:
        case NavState::Inactive:
            reset();
            return true;
        case NavState::Active:
            if (routeActive_) return true;
            if (route_ == std::numeric_limits<std::uint64_t>::max() ||
                !navigation_.start({projection_, route_ + 1, 1})) return false;
            ++route_;
            sequence_ = 1;
            routeActive_ = true;
            return true;
        case NavState::Rerouting:
            return !routeActive_ || record(navigation_.recalculating(nextEvent()));
        }
        return false;
    }

    bool receiveTurn(const std::uint8_t* bytes, std::size_t size,
                     ClusterNavigation::TimePoint now) {
        if (!routeActive_) return false;
        std::uint64_t type = 0;
        std::uint64_t meters = 0;
        // Deprecated NavigationTurnEvent from the 16.1/16.2 reference:
        // the maneuver type is field 2 and the distance in meters is field 5.
        if (readFields(bytes, size, 2, type, 5, meters) &&
            meters <= ClusterNavigation::maxDistanceMeters() &&
            record(navigation_.update(nextEvent(), maneuverFor(type), static_cast<std::uint32_t>(meters), now)))
            return true;
        invalidateCue();
        return false;
    }

    static Maneuver maneuverFor(std::uint64_t type) {
        switch (type) {
        case 5: case 7: case 9: return Maneuver::Left;
        case 6: case 8: case 10: return Maneuver::Right;
        case 11: case 12: return Maneuver::UTurn;
        case 36: return Maneuver::Straight;
        default: return Maneuver::None;
        }
    }

    ClusterNavigation::EventKey nextEvent() const {
        return {projection_, route_, sequence_ + 1};
    }

    bool record(bool accepted) {
        if (accepted) ++sequence_;
        return accepted;
    }

    void invalidateCue() {
        if (routeActive_) record(navigation_.invalidateCue(nextEvent()));
    }

    ClusterNavigation& navigation_;
    const std::uint64_t projection_;
    const ClusterWireProfile profile_;
    std::uint64_t route_ = 0;
    std::uint64_t sequence_ = 0;
    bool routeActive_ = false;
};

} // namespace entrynav_lab
