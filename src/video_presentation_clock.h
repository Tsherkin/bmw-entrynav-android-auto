// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ENTRY_NAV_VIDEO_PRESENTATION_CLOCK_H
#define ENTRY_NAV_VIDEO_PRESENTATION_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct video_presentation_clock {
    uint32_t ticks_per_second;
    uint64_t lead_ns;
    uint64_t origin_ns;
    int64_t origin_pts;
    int64_t last_pts;
    bool anchored;
};

enum video_presentation_result {
    VIDEO_PRESENTATION_OK,
    VIDEO_PRESENTATION_UNKNOWN_PTS,
    VIDEO_PRESENTATION_OUT_OF_ORDER,
    VIDEO_PRESENTATION_OVERFLOW,
    VIDEO_PRESENTATION_INVALID
};

// Initialize at the beginning of each presentation epoch (stream changes, seeks, restarts).
// Supply a verified tick rate, and pass only decoded presentation-order timestamps.
bool video_presentation_clock_init(struct video_presentation_clock *clock, uint32_t ticks_per_second,
                                   uint64_t lead_ns);

// Align the first known timestamp to the supplied monotonic arrival time plus lead_ns.
// Subsequent deadlines use that anchor, independently of when a packet arrives.
// A missing, regressing or unrepresentable timestamp leaves the clock and output alone.
enum video_presentation_result video_presentation_deadline(struct video_presentation_clock *clock,
    int64_t pts, uint64_t monotonic_now_ns, uint64_t *deadline_ns);

// Map an elapsed media deadline to the first audio sample frame at or after it.
bool video_presentation_audio_frame(uint64_t elapsed_ns, uint32_t sample_rate, uint64_t *frame);

#ifdef __cplusplus
}
#endif
#endif
