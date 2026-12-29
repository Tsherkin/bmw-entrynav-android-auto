// SPDX-License-Identifier: GPL-3.0-or-later
// PC receiver. Only the local, test-certificate transport is configured here.
#include "startup_session.hpp"
#include "tls_memory_lab.hpp"
#include "simulated_accessory.hpp"
#include <sstream>
#include <f1x/aasdk/Messenger/Messenger.hpp>
#include <f1x/aasdk/Messenger/MessageInStream.hpp>
#include <f1x/aasdk/Messenger/MessageOutStream.hpp>
#include <openssl/evp.h>
#include <csignal>
#include <iomanip>
#include <iostream>

using namespace entrynav_lab;
using Clock = std::chrono::steady_clock;

static std::string digestString(EVP_MD_CTX* hash) {
    unsigned char bytes[EVP_MAX_MD_SIZE];
    unsigned count = 0;
    require(EVP_DigestFinal_ex(hash, bytes, &count) == 1, "Final digest");
    std::ostringstream result;
    for (unsigned i = 0; i < count; ++i)
        result << std::hex << std::setfill('0') << std::setw(2) << unsigned(bytes[i]);
    return result.str();
}

#ifdef ENTRYNAV_ARM_TEST
#include "arm_video.hpp"
#else
#include "display.hpp"
class VideoOutput {
    Display display;
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash{EVP_MD_CTX_new(), EVP_MD_CTX_free};
    std::unique_ptr<h264_stream, decltype(&h264_stream_destroy)> decoder{
        h264_stream_create(render, this), h264_stream_destroy};
    std::exception_ptr error;
    bool simulate;

    static int render(void* user, const h264_picture* picture) noexcept {
        auto& self = *static_cast<VideoOutput*>(user);
        try {
            if (self.focused) self.display.draw(*picture);
            require(EVP_DigestUpdate(self.hash.get(), picture->pixels, picture->size) == 1, "Pixel digest");
            if (++self.count == 1) {
                std::cerr << "First frame " << picture->width << "x" << picture->height << std::endl;
                if (self.simulate) self.display.simulateInput();
            }
            return 1;
        } catch (...) {
            self.error = std::current_exception();
            return 0;
        }
    }
    void check(int result) {
        if (error) std::rethrow_exception(error);
        if (!result) throw std::runtime_error(h264_stream_error(decoder.get()));
    }
public:
    bool focused = false;
    void setFocus(bool value) {
        if (focused && !value) display.clear();
        focused = value;
    }
    size_t count = 0;
    size_t frames() const { return count; }
    void poll(std::function<void(int)> rotate, std::function<void(bool)> select, std::function<void()> quit) {
        display.poll(rotate, select, quit);
    }
    explicit VideoOutput(bool test) : display(test), simulate(test) {
        require(decoder && hash && EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) == 1,
                "Video initialization failed");
    }
    MediaAdmission receive(const aa::common::DataConstBuffer& data) {
        // Accept arbitrary Annex B chunk boundaries and flush the last frame on shutdown.
        check(h264_stream_push(decoder.get(), data.cdata, data.size));
        return MediaAdmission::Accepted;
    }
    std::string finish() {
        check(h264_stream_finish(decoder.get()));
        return digestString(hash.get());
    }
};

#endif

static uint64_t nowUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
}

int main(int argc, char** argv) try {
    std::signal(SIGPIPE, SIG_IGN);
    require(argc == 6, "Usage: receiver FD CERT KEY TRUST test|demo");
    const bool test = std::string(argv[5]) == "test";
    require(test || std::string(argv[5]) == "demo", "Unknown mode");
    boost::asio::io_service io;
    auto accessory = std::make_shared<SimulatedAccessory>(io, std::stoi(argv[1]));
    auto transport = std::make_shared<aa::transport::USBTransport>(io, accessory);
    auto tls = std::make_shared<VerifiedLabSSL>(argv[2], argv[3], argv[4], "entrynav-lab.invalid");
    auto cryptor = std::make_shared<StartupCryptor>(std::make_shared<ManagedCryptor>(tls));
    auto gate = std::make_shared<StartupGate>();
    auto input = std::make_shared<aa::messenger::MessageInStream>(io, transport, cryptor);
    auto messenger = std::make_shared<aa::messenger::Messenger>(io,
        std::make_shared<StartupGatedInput>(io, input, gate),
        std::make_shared<aa::messenger::MessageOutStream>(io, transport, cryptor));

    VideoOutput video(test);
    bool closed = false, quit = false;
    size_t inputs = 0;
    auto session = std::make_shared<StartupSession>(io, messenger, cryptor, gate,
        [&](uint64_t, const aa::common::DataConstBuffer& data) { return video.receive(data); },
        [&] { closed = true; transport->stop(); }, ControllerInput::Synthetic,
        PcmAudioSession::Sinks{}, MicrophoneInput::Disabled, VideoFocusPolicy::SyntheticDisplay);
    bool focused = false, selectDown = false;
    unsigned acquisitions = 0, releases = 0;
    const auto firstFrameLimit = Clock::now() + std::chrono::seconds(12);
    session->start();
    // Keep callbacks, decoding and SDL on one thread. Continue pumping the
    // window even while waiting for the peer or a delayed handshake.
    while (!closed) {
        io.run_one_for(std::chrono::milliseconds(5));
        if (closed) break;
        auto owner = session->receiver();
        if (!video.frames() && Clock::now() > firstFrameLimit) {
            session->stop();
            throw std::runtime_error(!owner ? "Startup timed out" :
                owner->state() != ReceiverSession::State::Active ? "Discovery timed out" :
                !acquisitions ? "No video focus" : "No decoded frame");
        }
        bool granted = owner && owner->syntheticDisplayFocused();
        if (granted != focused) {
            focused = granted;
            if (granted) ++acquisitions;
            else {
                ++releases;
                if (selectDown && owner && owner->sendSelect(nowUs(), false)) ++inputs;
                selectDown = false;
            }
#ifndef ENTRYNAV_ARM_TEST
            video.setFocus(granted);
#endif
        }
        video.poll(
            [&](int d) { if (focused && owner->sendRotary(nowUs(), d)) ++inputs; },
            [&](bool down) {
                if (focused && down != selectDown && owner->sendSelect(nowUs(), down)) {
                    selectDown = down;
                    ++inputs;
                }
            },
            [&] { quit = true; session->stop(); });
    }
    io.restart();
    io.poll();
    if (quit) return 2;
    if (session->state() != StartupSession::State::Stopped)
        throw std::runtime_error("Session failed: " + session->failure());
    const auto digest = video.finish();
    std::cout << "{\"frames\":" << video.frames() << ",\"sha256\":\"" << digest
              << "\",\"input_events\":" << inputs
              << ",\"focus_grants\":" << acquisitions << ",\"focus_releases\":" << releases
              << ",\"short_reads\":" << accessory->in.partial
              << ",\"short_writes\":" << accessory->out.partial << "}" << std::endl;
    return 0;
} catch (const std::exception& e) {
    std::cerr << "Receiver: " << e.what() << std::endl;
    return 1;
}
