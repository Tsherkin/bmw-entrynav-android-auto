// SPDX-License-Identifier: GPL-3.0-or-later
// PCM output services for the offline receiver. Each sink owns its buffer budget.
#pragma once
#include "media_retry.hpp"
#include <array>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <aasdk_proto/ServiceDiscoveryResponseMessage.pb.h>
#include <f1x/aasdk/Channel/AV/IAudioServiceChannelEventHandler.hpp>
#include <f1x/aasdk/Channel/AV/AudioServiceChannel.hpp>

namespace entrynav_lab {
namespace aa = f1x::aasdk;

class PcmAudioSession final : public aa::channel::av::IAudioServiceChannelEventHandler,
                              public std::enable_shared_from_this<PcmAudioSession> {
public:
    using SinkResult = MediaAdmission;
    // Accept only after retaining or consuming the whole packet. Full leaves
    // the sink unchanged so the same bytes can be submitted again.
    using Sink = std::function<SinkResult(uint64_t, const aa::common::DataConstBuffer&)>;
    using ErrorSink = std::function<void(const std::string&)>;
    enum Output { Media, Speech, System, Count };
    using Sinks = std::array<Sink, Count>;
    struct Profile {
        aa::messenger::ChannelId channel;
        aa::proto::enums::AudioType::Enum role;
        unsigned sampleRate;
        unsigned channels;
    };
    static constexpr size_t maxPcmBytes = 64 * 1024;
    static constexpr std::chrono::milliseconds sinkTimeout() { return MediaRetry::timeout(); }

    static const std::array<Profile, Count>& profiles() {
        using Channel = aa::messenger::ChannelId;
        using Role = aa::proto::enums::AudioType;
        static const std::array<Profile, Count> values{{
            {Channel::MEDIA_AUDIO, Role::MEDIA, 48000, 2},
            {Channel::SPEECH_AUDIO, Role::SPEECH, 16000, 1},
            {Channel::SYSTEM_AUDIO, Role::SYSTEM, 16000, 1}
        }};
        return values;
    }

    static size_t indexOf(aa::messenger::ChannelId channel) {
        const auto& values = profiles();
        for(size_t i = 0; i < values.size(); ++i) if(values[i].channel == channel) return i;
        return Count;
    }

    PcmAudioSession(boost::asio::io_service& io, aa::messenger::IMessenger::Pointer messenger,
                    const Profile& profile, Sink sink, ErrorSink errorSink)
        : strand_(io), retry_(io),
          channel_(std::make_shared<aa::channel::av::AudioServiceChannel>(strand_, std::move(messenger), profile.channel)),
          sink_(std::move(sink)), errorSink_(std::move(errorSink)), bytesPerFrame_(2 * profile.channels) {
        if(!sink_ || !errorSink_ || (profile.channels!=1 && profile.channels!=2))
            throw std::invalid_argument("A PCM output requires mono or stereo and sink callbacks");
    }

    static void advertise(aa::proto::messages::ServiceDiscoveryResponse& response, const Profile& profile) {
        auto descriptor = response.add_channels();
        descriptor->set_channel_id(static_cast<unsigned>(profile.channel));
        auto av = descriptor->mutable_av_channel();
        av->set_stream_type(aa::proto::enums::AVStreamType::AUDIO);
        av->set_audio_type(profile.role);
        auto config = av->add_audio_configs();
        config->set_sample_rate(profile.sampleRate);
        config->set_bit_depth(16);
        config->set_channel_count(profile.channels);
    }

    void start() { receive(); }
    void stop() {
        state_ = State::Closed;
        retry_.clear();
    }
    bool waitingForSink() const { return state_ == State::WaitingForSink; }

    void onChannelOpenRequest(const aa::proto::messages::ChannelOpenRequest& request) override {
        if(state_ == State::Closed) return;
        if(state_ != State::AwaitOpen || request.channel_id() != static_cast<int>(channel_->getId())) {
            fail("Unexpected PCM channel open");
            return;
        }
        aa::proto::messages::ChannelOpenResponse reply;
        reply.set_status(aa::proto::enums::Status::OK);
        channel_->sendChannelOpenResponse(reply, resumeAfterSend(State::AwaitSetup));
    }

    void onAVChannelSetupRequest(const aa::proto::messages::AVChannelSetupRequest& request) override {
        if(state_ == State::Closed) return;
        if(state_ != State::AwaitSetup) {
            fail("PCM setup outside open channel");
            return;
        }
        aa::proto::messages::AVChannelSetupResponse reply;
        if(request.config_index() == 0) {
            reply.set_media_status(aa::proto::enums::AVChannelSetupStatus::OK);
            reply.set_max_unacked(1);
            reply.add_configs(0);
            channel_->sendAVChannelSetupResponse(reply, resumeAfterSend(State::Ready));
        } else {
            reply.set_media_status(aa::proto::enums::AVChannelSetupStatus::FAIL);
            reply.set_max_unacked(0);
            channel_->sendAVChannelSetupResponse(reply, resumeAfterSend(State::AwaitSetup));
        }
    }

    void onAVChannelStartIndication(const aa::proto::messages::AVChannelStartIndication& request) override {
        if(state_ == State::Closed) return;
        if(state_ != State::Ready || request.config() != 0 || request.session() < 0) {
            fail("Invalid PCM audio start");
            return;
        }
        session_ = request.session();
        state_ = State::Streaming;
        receive();
    }

    void onAVChannelStopIndication(const aa::proto::messages::AVChannelStopIndication&) override {
        if(state_ == State::Closed) return;
        if(state_ != State::Streaming) {
            fail("PCM audio stop outside stream");
            return;
        }
        state_ = State::Ready;
        receive();
    }

    void onAVMediaWithTimestampIndication(uint64_t timestamp, const aa::common::DataConstBuffer& pcm) override {
        if(state_ == State::Closed) return;
        if(state_ != State::Streaming) {
            fail("PCM audio data outside stream");
            return;
        }
        if(pcm.size == 0 || pcm.size > maxPcmBytes || pcm.size % bytesPerFrame_ != 0) {
            fail("Invalid PCM packet size");
            return;
        }
        try {
            switch(sink_(timestamp, pcm)) {
            case SinkResult::Rejected:
                fail("PCM sink rejected packet");
                return;
            case SinkResult::Accepted:
                acknowledge();
                return;
            case SinkResult::Full:
                retry_.retain(timestamp,pcm);
                state_ = State::WaitingForSink;
                armRetry();
                return;
            }
        } catch(const std::exception& error) {
            fail(error.what());
        }
    }

    void onAVMediaIndication(const aa::common::DataConstBuffer& pcm) override {
        onAVMediaWithTimestampIndication(0, pcm);
    }

    void onChannelError(const aa::error::Error& error) override { fail(error.what()); }

private:
    enum class State { AwaitOpen, AwaitSetup, Ready, Streaming, WaitingForSink, Closed };

    void acknowledge() {
        aa::proto::messages::AVMediaAckIndication ack;
        ack.set_session(session_);
        ack.set_value(1);
        channel_->sendAVMediaAckIndication(ack, resumeAfterSend(State::Streaming));
    }

    void armRetry() {
        std::weak_ptr<PcmAudioSession> weak = shared_from_this();
        retry_.wait(strand_,[weak](const boost::system::error_code& error) {
            if(auto self = weak.lock()) self->retry(error);
        });
    }

    void retry(const boost::system::error_code& error) {
        if(!waitingForSink()) return;
        if(error || retry_.expired()) {
            fail(error ? error.message() : "PCM sink backpressure deadline expired");
            return;
        }
        try {
            switch(sink_(retry_.timestamp(),retry_.bytes())) {
            case SinkResult::Rejected:
                fail("PCM sink rejected packet");
                return;
            case SinkResult::Accepted:
                retry_.clear();
                state_ = State::Streaming;
                acknowledge();
                return;
            case SinkResult::Full:
                armRetry();
                return;
            }
        } catch(const std::exception& exception) {
            fail(exception.what());
        }
    }

    void receive() { if(state_ != State::Closed) channel_->receive(shared_from_this()); }
    void fail(const std::string& reason) {
        if(state_ == State::Closed) return;
        stop();
        errorSink_(reason);
    }

    aa::channel::SendPromise::Pointer resumeAfterSend(State next) {
        auto result = aa::channel::SendPromise::defer(strand_);
        std::weak_ptr<PcmAudioSession> weak = shared_from_this();
        result->then([weak, next] {
            if(auto self = weak.lock()) {
                if(self->state_ == State::Closed) return;
                self->state_ = next;
                self->receive();
            }
        }, [weak](const aa::error::Error& error) {
            if(auto self = weak.lock()) self->onChannelError(error);
        });
        return result;
    }

    boost::asio::io_service::strand strand_;
    MediaRetry retry_;
    aa::channel::av::IAudioServiceChannel::Pointer channel_;
    Sink sink_;
    ErrorSink errorSink_;
    size_t bytesPerFrame_;
    State state_ = State::AwaitOpen;
    int32_t session_ = 0;
};
}
