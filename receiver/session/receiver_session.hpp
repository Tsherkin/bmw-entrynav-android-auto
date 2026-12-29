// SPDX-License-Identifier: GPL-3.0-or-later
// Headless lab coordinator at the POST-AUTHENTICATION IMessenger boundary.
// No TLS bypass/implementation, device access, sockets or BMW services here.
// Call on one io_service thread; callers supply transport and ping scheduling.
#pragma once
#include "cluster_navigation.hpp"
#include "input_session.hpp"
#include "microphone_session.hpp"
#include "navigation_session.hpp"
#include "pcm_audio_session.hpp"
#include "video_session.hpp"
#include <f1x/aasdk/Channel/Control/ControlServiceChannel.hpp>
#include <f1x/aasdk/Channel/Control/IControlServiceChannelEventHandler.hpp>

namespace entrynav_lab {
class ReceiverSession final : public aa::channel::control::IControlServiceChannelEventHandler,
                              public std::enable_shared_from_this<ReceiverSession> {
public:
    enum class State { Idle, AwaitDiscovery, Discovering, Active, Stopping, Stopped, Failed };
    // closeTransport must cancel the owner's pending transport operations and
    // must not throw. This SDK's Messenger::stop only clears queued messages.
    ReceiverSession(boost::asio::io_service& io,aa::messenger::IMessenger::Pointer messenger,VideoSession::Sink sink,
                    std::function<void()> closeTransport,ControllerInput controllerInput=ControllerInput::Disabled,
                    PcmAudioSession::Sinks audioSinks={},MicrophoneInput microphone=MicrophoneInput::Disabled,
                    VideoFocusPolicy videoFocus=VideoFocusPolicy::Disabled,
                    std::shared_ptr<ClusterNavigation> cluster={},
                    ClusterWireProfile clusterWire=ClusterWireProfile::Disabled)
        : io_(io),strand_(io),messenger_(std::move(messenger)),
          control_(std::make_shared<aa::channel::control::ControlServiceChannel>(strand_,messenger_)),
          sink_(std::move(sink)),closeTransport_(std::move(closeTransport)),controllerInput_(controllerInput),
          audioSinks_(std::move(audioSinks)),microphoneMode_(microphone),videoFocus_(videoFocus),
          cluster_(std::move(cluster)),clusterWire_(clusterWire) {
        if(!closeTransport_)throw std::invalid_argument("Transport cleanup callback required");
        if(clusterWire_!=ClusterWireProfile::Disabled && !cluster_)
            throw std::invalid_argument("Navigation channel requires a cluster model");
    }

    void startPostAuthentication() {
        if(state_!=State::Idle) {fail("Session already started");return;}
        state_=State::AwaitDiscovery;receive();
    }
    void stop() {
        if(terminal())return;
        state_=State::Stopped;teardown();
    }
    State state() const {return state_;}
    const std::string& failure() const {return failure_;}
    bool pingPending() const {return pingPending_;}
    size_t acceptedPackets() const {return video_?video_->acceptedPackets():0;}
    bool syntheticDisplayFocused() const {return state_==State::Active && video_ && video_->syntheticDisplayFocused();}
    uint64_t syntheticClusterProjection() const {return clusterProjection_;}
    bool admitsNavigation(const aa::messenger::Message& message, unsigned id) const {
        return state_==State::Active && navigation_ && navigation_->admits(message,id);
    }
    bool audioActive(size_t index) const {
        return state_==State::Active && index<audio_.size() && bool(audio_[index]);
    }
    bool audioWaitingForSink(size_t index) const {
        return audioActive(index) && audio_[index]->waitingForSink();
    }
    bool videoWaitingForSink() const {
        return state_==State::Active && video_ && video_->waitingForSink();
    }
    bool microphoneActive() const {return state_==State::Active && bool(microphone_);}
    bool sendMicrophone(uint64_t timestamp,const aa::common::Data& pcm) {
        return microphoneActive() && microphone_->send(timestamp,pcm);
    }
    bool sendRotary(uint64_t timestamp,int detent) {
        return state_==State::Active && input_ && input_->sendRotary(timestamp,detent);
    }
    bool sendSelect(uint64_t timestamp,bool pressed) {
        return state_==State::Active && input_ && input_->sendSelect(timestamp,pressed);
    }
    void ping(int64_t timestamp) {
        if(terminal())return;
        if(state_!=State::Active || pingPending_) {fail("Ping outside active session or already pending");return;}
        pingPending_=true;pingTimestamp_=timestamp;
        aa::proto::messages::PingRequest r;r.set_timestamp(timestamp);
        control_->sendPingRequest(r,promise());
    }
    // Deterministic lab clock boundary; the production timer is not implemented.
    void expirePing() {if(pingPending_ && !terminal())fail("Ping deadline expired");}

    void onServiceDiscoveryRequest(const aa::proto::messages::ServiceDiscoveryRequest&) override {
        if(terminal())return;
        if(state_!=State::AwaitDiscovery) {fail("Unexpected discovery request");return;}
        state_=State::Discovering;
        aa::proto::messages::ServiceDiscoveryResponse reply;
        reply.set_head_unit_name("EntryNav offline lab");
        reply.set_headunit_manufacturer("Research prototype");
        reply.set_headunit_model("PC synthetic receiver");
        reply.set_sw_version("lab-1");
        // DPI is a synthetic lab parameter, not a BMW screen measurement.
        auto d=reply.add_channels();d->set_channel_id(3);
        auto av=d->mutable_av_channel();av->set_stream_type(aa::proto::enums::AVStreamType::VIDEO);
        auto config=av->add_video_configs();config->set_video_resolution(aa::proto::enums::VideoResolution::_480p);
        config->set_video_fps(aa::proto::enums::VideoFPS::_30);config->set_dpi(160);
        if(controllerInput_==ControllerInput::Synthetic)InputSession::advertise(reply);
        for(size_t i=0;i<audioSinks_.size();++i) {
            if(audioSinks_[i])PcmAudioSession::advertise(reply,PcmAudioSession::profiles()[i]);
        }
        if(microphoneMode_==MicrophoneInput::Synthetic)MicrophoneSession::advertise(reply);
        if(clusterWire_!=ClusterWireProfile::Disabled)NavigationSession::advertise(reply);
        std::weak_ptr<ReceiverSession> weak=shared_from_this();
        control_->sendServiceDiscoveryResponse(reply,promise([weak] {
            if(auto self=weak.lock()) {
                if(self->state_!=State::Discovering)return;
                self->video_=std::make_shared<VideoSession>(self->io_,self->messenger_,self->sink_,[weak](const std::string& reason) {
                    if(auto owner=weak.lock())owner->fail("Video: "+reason);
                },self->videoFocus_);
                if(self->controllerInput_==ControllerInput::Synthetic) {
                    self->input_=std::make_shared<InputSession>(self->io_,self->messenger_,[weak](const std::string& reason) {
                        if(auto owner=weak.lock())owner->fail("Input: "+reason);
                    });
                    self->input_->start();
                }
                for(size_t i=0;i<self->audioSinks_.size();++i) {
                    if(!self->audioSinks_[i])continue;
                    self->audio_[i]=std::make_shared<PcmAudioSession>(self->io_,self->messenger_,
                        PcmAudioSession::profiles()[i],self->audioSinks_[i],
                        [weak](const std::string& reason) {if(auto owner=weak.lock())owner->fail("Audio: "+reason);});
                    self->audio_[i]->start();
                }
                if(self->microphoneMode_==MicrophoneInput::Synthetic) {
                    self->microphone_=std::make_shared<MicrophoneSession>(self->io_,self->messenger_,
                        [weak](const std::string& reason) {if(auto owner=weak.lock())owner->fail("Microphone: "+reason);});
                    self->microphone_->start();
                }
                self->state_=State::Active;
                if(self->cluster_)self->clusterProjection_=self->cluster_->connectProjection();
                if(self->clusterWire_!=ClusterWireProfile::Disabled) {
                    if(!self->clusterProjection_) {self->fail("Cluster projection token unavailable");return;}
                    self->navigation_=std::make_shared<NavigationSession>(self->strand_,self->messenger_,
                        *self->cluster_,self->clusterProjection_,self->clusterWire_,[weak](const std::string& reason) {
                            if(auto owner=weak.lock())owner->fail("Navigation: "+reason);
                        });
                    self->navigation_->start();
                }
                self->video_->start();self->receive();
            }
        }));
    }
    void onAudioFocusRequest(const aa::proto::messages::AudioFocusRequest& request) override {
        if(terminal())return;
        if(state_!=State::Active) {fail("Audio focus before discovery");return;}
        // Simulate media focus only when a lab sink is present. The AV
        // lifecycle remains independent of a vehicle's audio focus policy.
        const bool gain=audioActive(PcmAudioSession::Media) && request.audio_focus_type()==aa::proto::enums::AudioFocusType::GAIN;
        aa::proto::messages::AudioFocusResponse r;
        r.set_audio_focus_state(gain?aa::proto::enums::AudioFocusState::GAIN:aa::proto::enums::AudioFocusState::LOSS);
        control_->sendAudioFocusResponse(r,promise());receive();
    }
    void onShutdownRequest(const aa::proto::messages::ShutdownRequest&) override {
        if(terminal())return;
        if(state_!=State::Active && state_!=State::AwaitDiscovery) {fail("Unexpected shutdown request");return;}
        state_=State::Stopping;pingPending_=false;
        clearClusterProjection(true);
        if(video_)video_->shutdown();
        if(input_)input_->stop();
        stopAudio();
        aa::proto::messages::ShutdownResponse r;
        std::weak_ptr<ReceiverSession> weak=shared_from_this();
        control_->sendShutdownResponse(r,promise([weak] {
            if(auto self=weak.lock())if(self->state_==State::Stopping)self->stop();
        }));
    }
    void onPingResponse(const aa::proto::messages::PingResponse& r) override {
        if(terminal())return;
        if(state_!=State::Active || !pingPending_ || r.timestamp()!=pingTimestamp_) {fail("Unmatched ping response");return;}
        pingPending_=false;receive();
    }
    void onVersionResponse(uint16_t,uint16_t,aa::proto::enums::VersionResponseStatus::Enum) override {fail("Version message after authentication boundary");}
    void onHandshake(const aa::common::DataConstBuffer&) override {fail("Handshake after authentication boundary");}
    void onNavigationFocusRequest(const aa::proto::messages::NavigationFocusRequest& request) override {
        if(terminal())return;
        if(state_!=State::Active || !navigation_) {fail("Navigation focus is not implemented");return;}
        constexpr unsigned nativeFocus=1, projectedFocus=2;
        if(request.type()!=nativeFocus && request.type()!=projectedFocus) {fail("Unsupported navigation focus");return;}
        if(request.type()==nativeFocus)navigation_->setProjectedFocus(false);
        aa::proto::messages::NavigationFocusResponse reply;
        reply.set_type(request.type());
        std::weak_ptr<ReceiverSession> weak=shared_from_this();
        control_->sendNavigationFocusResponse(reply,promise([weak,projected=request.type()==projectedFocus] {
            if(auto self=weak.lock()) {
                if(self->state_!=State::Active)return;
                self->navigation_->setProjectedFocus(projected);
                self->receive();
            }
        }));
    }
    void onShutdownResponse(const aa::proto::messages::ShutdownResponse&) override {fail("Unsolicited shutdown response");}
    void onChannelError(const aa::error::Error& e) override {fail(e.what());}
private:
    bool terminal() const {return state_==State::Stopped || state_==State::Failed;}
    void clearClusterProjection(bool graceful=false) {
        if(navigation_)navigation_->stop(graceful);
        if(!clusterProjection_)return;
        cluster_->projectionDisconnected(clusterProjection_);
        clusterProjection_=0;
    }
    void stopAudio() {
        for(const auto& channel:audio_)if(channel)channel->stop();
        if(microphone_)microphone_->stop();
    }
    void teardown() {
        pingPending_=false;
        clearClusterProjection();
        if(video_)video_->shutdown();
        if(input_)input_->stop();
        stopAudio();
        messenger_->stop();closeTransport_();
    }
    void fail(const std::string& reason) {if(terminal())return;failure_=reason;state_=State::Failed;teardown();}
    void receive() {if(!terminal() && state_!=State::Stopping)control_->receive(shared_from_this());}
    aa::channel::SendPromise::Pointer promise(std::function<void()> complete={}) {
        auto p=aa::channel::SendPromise::defer(strand_);std::weak_ptr<ReceiverSession> weak=shared_from_this();
        p->then([weak,complete] {if(auto self=weak.lock())if(!self->terminal() && complete)complete();},
                [weak](const aa::error::Error& e) {if(auto self=weak.lock())self->onChannelError(e);});
        return p;
    }
    boost::asio::io_service& io_;boost::asio::io_service::strand strand_;
    aa::messenger::IMessenger::Pointer messenger_;
    aa::channel::control::ControlServiceChannel::Pointer control_;
    VideoSession::Sink sink_;std::function<void()> closeTransport_;std::shared_ptr<VideoSession> video_;
    ControllerInput controllerInput_;std::shared_ptr<InputSession> input_;
    PcmAudioSession::Sinks audioSinks_;
    std::array<std::shared_ptr<PcmAudioSession>,PcmAudioSession::Count> audio_{};
    MicrophoneInput microphoneMode_;
    std::shared_ptr<MicrophoneSession> microphone_;
    VideoFocusPolicy videoFocus_;
    std::shared_ptr<ClusterNavigation> cluster_;
    ClusterWireProfile clusterWire_;
    std::shared_ptr<NavigationSession> navigation_;
    uint64_t clusterProjection_=0;
    State state_=State::Idle;std::string failure_;bool pingPending_=false;int64_t pingTimestamp_=0;
};
}
