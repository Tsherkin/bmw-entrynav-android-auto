// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic 16 kHz mono PCM uplink on the pinned AASDK AV input channel.
#pragma once
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <aasdk_proto/ServiceDiscoveryResponseMessage.pb.h>
#include <f1x/aasdk/Channel/AV/AVInputServiceChannel.hpp>
#include <f1x/aasdk/Channel/AV/IAVInputServiceChannelEventHandler.hpp>

namespace entrynav_lab {
namespace aa = f1x::aasdk;

enum class MicrophoneInput { Disabled, Synthetic };

class MicrophoneSession final : public aa::channel::av::IAVInputServiceChannelEventHandler,
                                public std::enable_shared_from_this<MicrophoneSession> {
public:
    using ErrorSink = std::function<void(const std::string&)>;

    MicrophoneSession(boost::asio::io_service& io, aa::messenger::IMessenger::Pointer messenger, ErrorSink errorSink)
        : strand_(io), channel_(std::make_shared<aa::channel::av::AVInputServiceChannel>(strand_, std::move(messenger))),
          errorSink_(std::move(errorSink)) {}

    static void advertise(aa::proto::messages::ServiceDiscoveryResponse& reply) {
        auto descriptor = reply.add_channels();
        descriptor->set_channel_id(static_cast<unsigned>(aa::messenger::ChannelId::AV_INPUT));
        auto input = descriptor->mutable_av_input_channel();
        input->set_stream_type(aa::proto::enums::AVStreamType::AUDIO);
        auto config = input->mutable_audio_config();
        config->set_sample_rate(16000);
        config->set_channel_count(1);
        config->set_bit_depth(16);
    }

    void start() { receive(); }
    void stop() {
        state_ = State::Closed;
        awaitingAck_ = false;
    }

    bool send(uint64_t timestamp, const aa::common::Data& pcm) {
        if(state_ != State::Capturing || awaitingAck_ || pcm.empty() || pcm.size() > 4096 || pcm.size() % 2 != 0)
            return false;
        awaitingAck_ = true;
        channel_->sendAVMediaWithTimestampIndication(timestamp, pcm, sendPromise());
        return true;
    }

    void onChannelOpenRequest(const aa::proto::messages::ChannelOpenRequest& request) override {
        if(state_ == State::Closed) return;
        if(state_ != State::AwaitChannel || request.channel_id() != static_cast<int>(aa::messenger::ChannelId::AV_INPUT)) {
            fail("Unexpected microphone channel open");
            return;
        }
        aa::proto::messages::ChannelOpenResponse reply;
        reply.set_status(aa::proto::enums::Status::OK);
        channel_->sendChannelOpenResponse(reply, afterReply(State::AwaitSetup));
    }

    void onAVChannelSetupRequest(const aa::proto::messages::AVChannelSetupRequest& request) override {
        if(state_ == State::Closed) return;
        if(state_ != State::AwaitSetup) {
            fail("Microphone setup outside open channel");
            return;
        }
        const bool supported = request.config_index() == 0;
        aa::proto::messages::AVChannelSetupResponse reply;
        using Status = aa::proto::enums::AVChannelSetupStatus;
        reply.set_media_status(supported ? Status::OK : Status::FAIL);
        reply.set_max_unacked(supported ? 1 : 0);
        if(supported) reply.add_configs(0);
        channel_->sendAVChannelSetupResponse(reply, afterReply(supported ? State::Ready : State::AwaitSetup));
    }

    void onAVInputOpenRequest(const aa::proto::messages::AVInputOpenRequest& request) override {
        if(state_ == State::Closed) return;
        if(request.open()) {
            if(state_ != State::Ready) {
                fail("Unexpected microphone capture request");
                return;
            }
            if(request.anc() || request.ec() || request.max_unacked() <= 0) {
                reply(1, State::Ready);
                return;
            }
            if(session_ == std::numeric_limits<int32_t>::max()) {
                fail("Microphone session counter exhausted");
                return;
            }
            ++session_;
            reply(0, State::Capturing);
        } else {
            if(state_ != State::Capturing) {
                fail("Microphone close outside active capture");
                return;
            }
            // End admission immediately, including any packet awaiting an ACK.
            state_ = State::Ready;
            awaitingAck_ = false;
            reply(0, State::Ready);
        }
    }

    void onAVMediaAckIndication(const aa::proto::messages::AVMediaAckIndication& ack) override {
        if(state_ == State::Closed) return;
        if(ack.session() > 0 && (ack.session() < session_ ||
           (ack.session() == session_ && state_ == State::Ready))) {
            receive(); // Late ACK from completed capture; does not release credit.
            return;
        }
        if(state_ != State::Capturing || !awaitingAck_ || ack.session() != session_ || ack.value() != 1) {
            fail("Unexpected microphone ACK");
            return;
        }
        awaitingAck_ = false;
        receive();
    }

    void onChannelError(const aa::error::Error& error) override { fail(error.what()); }

private:
    enum class State { AwaitChannel, AwaitSetup, Ready, Capturing, Closed };

    void receive() { if(state_ != State::Closed) channel_->receive(shared_from_this()); }

    void fail(const std::string& reason) {
        if(state_ == State::Closed) return;
        stop();
        errorSink_(reason);
    }

    aa::channel::SendPromise::Pointer sendPromise(std::function<void(MicrophoneSession&)> done = {}) {
        auto result = aa::channel::SendPromise::defer(strand_);
        std::weak_ptr<MicrophoneSession> weak = shared_from_this();
        result->then([weak, done] {
            if(auto self = weak.lock()) if(self->state_ != State::Closed && done) done(*self);
        }, [weak](const aa::error::Error& error) {
            if(auto self = weak.lock()) self->onChannelError(error);
        });
        return result;
    }

    aa::channel::SendPromise::Pointer afterReply(State next) {
        return sendPromise([next](MicrophoneSession& self) {
            self.state_ = next;
            self.receive();
        });
    }

    void reply(unsigned status, State next) {
        aa::proto::messages::AVInputOpenResponse response;
        response.set_session(session_);
        response.set_value(status);
        channel_->sendAVInputOpenResponse(response, afterReply(next));
    }

    boost::asio::io_service::strand strand_;
    aa::channel::av::AVInputServiceChannel::Pointer channel_;
    ErrorSink errorSink_;
    State state_ = State::AwaitChannel;
    int32_t session_ = 0;
    bool awaitingAck_ = false;
};
}
