// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gst010_cpu_decoder.h"
#include <atomic>
#include <cstdlib>

// QEMU-only output using the lab's public GStreamer libraries. The SDK runs
// on the main thread. The decoder owns the hash until it has drained.
class VideoOutput {
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash{EVP_MD_CTX_new(), EVP_MD_CTX_free};
    std::atomic<unsigned> count{0};
    uint64_t submitted = 0;
    bool inputSent = false;
    std::unique_ptr<gst010_cpu_decoder, decltype(&gst010_cpu_destroy)> decoder{nullptr, gst010_cpu_destroy};

    static int picture(void* opaque, const gst010_cpu_picture* p) {
        auto& self = *static_cast<VideoOutput*>(opaque);
        if (p->width != 800 || p->height != 480 || p->bytes != 800 * 480 * 3 / 2 ||
            EVP_DigestUpdate(self.hash.get(), p->pixels, p->bytes) != 1) return 0;
        ++self.count;
        return 1;
    }
public:
    explicit VideoOutput(bool test) {
        auto app = std::getenv("LAB_APP");
        auto ffmpeg = std::getenv("LAB_FFMPEG");
        require(test && app && ffmpeg && gst010_cpu_load_plugins(app, ffmpeg), "Public plug-ins unavailable");
        require(hash && EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) == 1, "Digest init");
        decoder.reset(gst010_cpu_create(picture, this, 256 * 1024));
        require(bool(decoder), "GStreamer decoder unavailable");
    }
    unsigned frames() const { return count.load(); }
    void poll(std::function<void(int)> rotate, std::function<void(bool)> select, std::function<void()>) {
        if (frames() && !inputSent) {
            inputSent = true;
            rotate(1);
            select(true);
            select(false);
        }
    }
    MediaAdmission receive(const aa::common::DataConstBuffer& data) {
        // This fixture sends one complete access unit per packet, 30 Hz.
        const auto pts = 1000000000ULL * submitted / 30;
        switch (gst010_cpu_submit(decoder.get(), data.cdata, data.size, pts)) {
            case GST010_CPU_ACCEPTED: ++submitted; return MediaAdmission::Accepted;
            case GST010_CPU_FULL: return MediaAdmission::Full;
            default: return MediaAdmission::Rejected;
        }
    }
    std::string finish() {
        // The legacy parser needs the next Annex B boundary to release its
        // last picture. An access unit delimiter adds no coded picture.
        const uint8_t end[] = {0, 0, 0, 1, 9, 0xf0};
        require(gst010_cpu_submit(decoder.get(), end, sizeof(end), UINT64_MAX) == GST010_CPU_ACCEPTED,
                "Could not terminate the final access unit");
        require(gst010_cpu_finish(decoder.get()), "ARM decoder drain failed");
        if (!frames() || frames() != submitted)
            throw std::runtime_error("ARM decoded " + std::to_string(frames()) +
                                     " of " + std::to_string(submitted) + " frames");
        return digestString(hash.get());
    }
};
