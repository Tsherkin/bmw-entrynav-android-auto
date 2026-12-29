// SPDX-License-Identifier: GPL-3.0-or-later
// Headless video-channel prototype; integrates with the GPL AASDK interfaces.
// A caller must supply a transport/session and a bounded video sink. This class
// neither opens devices nor negotiates TLS. Config 0 is the only lab configuration.
#pragma once
#include "media_retry.hpp"
#include <functional>
#include <memory>
#include <string>
#include <f1x/aasdk/Channel/AV/VideoServiceChannel.hpp>
#include <f1x/aasdk/Channel/AV/IVideoServiceChannelEventHandler.hpp>

namespace entrynav_lab {
namespace aa = f1x::aasdk;
enum class VideoFocusPolicy { Disabled, SyntheticDisplay };

class VideoSession final : public aa::channel::av::IVideoServiceChannelEventHandler,
                           public std::enable_shared_from_this<VideoSession> {
public:
    enum class State { Closed, Open, Ready, Streaming, Failed, Terminated };
    using Sink=std::function<MediaAdmission(uint64_t,const aa::common::DataConstBuffer&)>;
    using ErrorSink=std::function<void(const std::string&)>;
    VideoSession(boost::asio::io_service& io,aa::messenger::IMessenger::Pointer messenger,Sink sink,
                 ErrorSink errorSink={},VideoFocusPolicy focusPolicy=VideoFocusPolicy::Disabled)
        : strand_(io), retry_(io), channel_(std::make_shared<aa::channel::av::VideoServiceChannel>(strand_,std::move(messenger))),
          sink_(std::move(sink)),errorSink_(std::move(errorSink)),focusPolicy_(focusPolicy) {}
    void start() {receive();}
    // The owner cancels messenger receives separately. Already queued callbacks
    // must also be harmless after session teardown.
    void shutdown() {retry_.clear();if(state_!=State::Failed)state_=State::Terminated;session_=-1;syntheticDisplayFocused_=false;}
    State state() const {return state_;}
    const std::string& failure() const {return failure_;}
    size_t acceptedPackets() const {return packets_;}
    bool syntheticDisplayFocused() const {return syntheticDisplayFocused_;}
    bool waitingForSink() const {return retry_.pending();}
    void onChannelOpenRequest(const aa::proto::messages::ChannelOpenRequest& r) override {
        if(terminal())return;
        if(state_!=State::Closed || r.channel_id()!=3) {fail("Unexpected channel open");return;}
        state_=State::Open;
        aa::proto::messages::ChannelOpenResponse reply;reply.set_status(aa::proto::enums::Status::OK);
        channel_->sendChannelOpenResponse(reply,promise());receive();
    }
    void onAVChannelSetupRequest(const aa::proto::messages::AVChannelSetupRequest& r) override {
        if(terminal())return;
        if(state_!=State::Open) {fail("Setup before open or repeated setup");return;}
        aa::proto::messages::AVChannelSetupResponse reply;
        if(r.config_index()!=0) {
            reply.set_media_status(aa::proto::enums::AVChannelSetupStatus::FAIL);
            reply.set_max_unacked(0);
        } else {
            state_=State::Ready;
            reply.set_media_status(aa::proto::enums::AVChannelSetupStatus::OK);
            reply.set_max_unacked(1);reply.add_configs(0);
        }
        channel_->sendAVChannelSetupResponse(reply,promise());receive();
    }
    void onAVChannelStartIndication(const aa::proto::messages::AVChannelStartIndication& r) override {
        if(terminal())return;
        if(state_!=State::Ready || r.config()!=0 || r.session()<0) {fail("Invalid start");return;}
        session_=r.session();state_=State::Streaming;receive();
    }
    void onAVChannelStopIndication(const aa::proto::messages::AVChannelStopIndication&) override {
        if(terminal())return;
        if(state_!=State::Streaming) {fail("Stop outside stream");return;}
        state_=State::Ready;session_=-1;syntheticDisplayFocused_=false;receive();
    }
    void onAVMediaWithTimestampIndication(uint64_t timestamp,const aa::common::DataConstBuffer& buffer) override {media(timestamp,buffer);}
    void onAVMediaIndication(const aa::common::DataConstBuffer& buffer) override {media(0,buffer);}
    void onVideoFocusRequest(const aa::proto::messages::VideoFocusRequest& request) override {
        if(terminal())return;
        using Mode=aa::proto::enums::VideoFocusMode;
        // The legacy SDK uses display index 0 for the single synthetic target.
        // Focus is separate from packet admission so the decoder can stay warm.
        const bool changeFocus=focusPolicy_==VideoFocusPolicy::SyntheticDisplay &&
            (state_==State::Ready || state_==State::Streaming) && request.disp_index()==0 &&
            (request.focus_mode()==Mode::FOCUSED || request.focus_mode()==Mode::UNFOCUSED);
        const bool focused=changeFocus && request.focus_mode()==Mode::FOCUSED;
        aa::proto::messages::VideoFocusIndication reply;
        reply.set_focus_mode(focused?Mode::FOCUSED:Mode::UNFOCUSED);
        reply.set_unrequested(false);
        channel_->sendVideoFocusIndication(reply,promise([changeFocus,focused](VideoSession& session) {
            if(changeFocus)session.syntheticDisplayFocused_=focused;
            session.receive();
        }));
    }
    void onChannelError(const aa::error::Error& e) override {fail(e.what());}
private:
    bool terminal() const {return state_==State::Failed || state_==State::Terminated;}
    void fail(const std::string& reason) {
        if(terminal())return;
        retry_.clear();state_=State::Failed;failure_=reason;syntheticDisplayFocused_=false;
        if(errorSink_)errorSink_(reason);
    }
    void receive() {if(!terminal())channel_->receive(shared_from_this());}
    aa::channel::SendPromise::Pointer promise(std::function<void(VideoSession&)> complete={}) {
        auto p=aa::channel::SendPromise::defer(strand_);
        std::weak_ptr<VideoSession> weak=shared_from_this();
        p->then([weak,complete] {
            if(complete)if(auto self=weak.lock())if(!self->terminal())complete(*self);
        },[weak](const aa::error::Error& e){if(auto self=weak.lock())self->onChannelError(e);});return p;
    }
    void media(uint64_t timestamp,const aa::common::DataConstBuffer& buffer) {
        if(terminal())return;
        if(waitingForSink()) {fail("Video packet exceeded pending credit");return;}
        if(state_!=State::Streaming || buffer.size==0 || buffer.size>4*1024*1024) {fail("Media outside stream or invalid size");return;}
        try {
            switch(sink_(timestamp,buffer)) {
            case MediaAdmission::Rejected: fail("Video sink rejected packet");return;
            case MediaAdmission::Accepted: acknowledge();return;
            case MediaAdmission::Full: retry_.retain(timestamp,buffer);armRetry();return;
            }
        }
        catch(const std::exception& e) {fail(e.what());return;}
    }
    void armRetry() {
        std::weak_ptr<VideoSession> weak=shared_from_this();
        retry_.wait(strand_,[weak](const boost::system::error_code& error) {
            if(auto self=weak.lock())self->retry(error);
        });
    }
    void retry(const boost::system::error_code& error) {
        if(terminal() || !waitingForSink())return;
        if(error || retry_.expired()) {fail(error?error.message():"Video sink backpressure deadline expired");return;}
        try {
            switch(sink_(retry_.timestamp(),retry_.bytes())) {
            case MediaAdmission::Rejected: fail("Video sink rejected packet");return;
            case MediaAdmission::Accepted: retry_.clear();acknowledge();return;
            case MediaAdmission::Full: armRetry();return;
            }
        } catch(const std::exception& e) {fail(e.what());}
    }
    void acknowledge() {
        ++packets_;
        aa::proto::messages::AVMediaAckIndication reply;reply.set_session(session_);reply.set_value(1);
        channel_->sendAVMediaAckIndication(reply,promise());receive();
    }
    boost::asio::io_service::strand strand_;
    MediaRetry retry_;
    aa::channel::av::VideoServiceChannel::Pointer channel_;
    Sink sink_;ErrorSink errorSink_;
    VideoFocusPolicy focusPolicy_;bool syntheticDisplayFocused_=false;
    State state_=State::Closed;int session_=-1;
    size_t packets_=0;std::string failure_;
};
}
