// SPDX-License-Identifier: GPL-3.0-or-later
#include "video_presentation_clock.h"

#define NS_PER_SECOND UINT64_C(1000000000)

bool video_presentation_clock_init(struct video_presentation_clock *clock, uint32_t ticks_per_second,
                                   uint64_t lead_ns)
{
    if (!clock || !ticks_per_second || ticks_per_second > NS_PER_SECOND)
        return false;
    *clock = (struct video_presentation_clock){.ticks_per_second = ticks_per_second, .lead_ns = lead_ns};
    return true;
}

enum video_presentation_result video_presentation_deadline(struct video_presentation_clock *clock,
    int64_t pts, uint64_t monotonic_now_ns, uint64_t *deadline_ns)
{
    if (!clock || !deadline_ns || !clock->ticks_per_second || clock->ticks_per_second > NS_PER_SECOND)
        return VIDEO_PRESENTATION_INVALID;
    if (pts == INT64_MIN)
        return VIDEO_PRESENTATION_UNKNOWN_PTS;
    if (!clock->anchored) {
        if (UINT64_MAX - monotonic_now_ns < clock->lead_ns)
            return VIDEO_PRESENTATION_OVERFLOW;
        clock->origin_pts = pts;
        clock->last_pts = pts;
        clock->origin_ns = monotonic_now_ns + clock->lead_ns;
        clock->anchored = true;
        *deadline_ns = clock->origin_ns;
        return VIDEO_PRESENTATION_OK;
    }
    if (pts < clock->last_pts)
        return VIDEO_PRESENTATION_OUT_OF_ORDER;

    // Unsigned subtraction keeps the exact nonnegative distance across a signed zero crossing.
    uint64_t ticks = (uint64_t)pts - (uint64_t)clock->origin_pts;
    uint64_t seconds = ticks / clock->ticks_per_second;
    uint64_t nanos = (ticks % clock->ticks_per_second) * NS_PER_SECOND / clock->ticks_per_second;
    uint64_t remaining = UINT64_MAX - clock->origin_ns;
    if (seconds > remaining / NS_PER_SECOND || nanos > remaining - seconds * NS_PER_SECOND)
        return VIDEO_PRESENTATION_OVERFLOW;
    *deadline_ns = clock->origin_ns + seconds * NS_PER_SECOND + nanos;
    clock->last_pts = pts;
    return VIDEO_PRESENTATION_OK;
}

bool video_presentation_audio_frame(uint64_t elapsed_ns, uint32_t sample_rate, uint64_t *frame)
{
    if (!sample_rate || !frame)
        return false;
    uint64_t seconds = elapsed_ns / NS_PER_SECOND;
    uint64_t nanos = elapsed_ns % NS_PER_SECOND;
    uint64_t fractional_frames = (nanos * sample_rate + NS_PER_SECOND - 1) / NS_PER_SECOND;
    if (seconds > (UINT64_MAX - fractional_frames) / sample_rate)
        return false;
    *frame = seconds * sample_rate + fractional_frames;
    return true;
}
