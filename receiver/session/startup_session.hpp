// SPDX-License-Identifier: GPL-3.0-or-later
// Lab startup policy built from the pinned AASDK/OpenAuto flow. No devices.
// Single io_service thread with explicit legacy version reply policy.
#pragma once
#include "receiver_session.hpp"
#include <f1x/aasdk/Messenger/IMessageInStream.hpp>
#include <f1x/aasdk/Messenger/ICryptor.hpp>
#include <f1x/aasdk/Version.hpp>
#include <aasdk_proto/AVChannelMessageIdsEnum.pb.h>
#include <aasdk_proto/InputChannelMessageIdsEnum.pb.h>
#include <boost/asio/steady_timer.hpp>
#include <chrono>

namespace entrynav_lab {
// MessageInStream decrypts before yielding a message to StartupGatedInput.
// Reject encrypted frames before TLS activation at that earlier boundary too.
class StartupCryptor final:public aa::messenger::ICryptor {
public:
    explicit StartupCryptor(aa::messenger::ICryptor::Pointer inner):inner_(std::move(inner)) {}
    void init() override {inner_->init();initialized_=true;}
    void deinit() override {initialized_=false;inner_->deinit();}
    bool isActive() const override {return initialized_ && inner_->isActive();}
    bool doHandshake() override {if(!initialized_)throw aa::error::Error(aa::error::ErrorCode::SSL_HANDSHAKE);return inner_->doHandshake();}
    aa::common::Data readHandshakeBuffer() override {if(!initialized_)throw aa::error::Error(aa::error::ErrorCode::SSL_BIO_READ);return inner_->readHandshakeBuffer();}
    void writeHandshakeBuffer(const aa::common::DataConstBuffer& b) override {if(!initialized_)throw aa::error::Error(aa::error::ErrorCode::SSL_BIO_WRITE);inner_->writeHandshakeBuffer(b);}
    size_t encrypt(aa::common::Data& out,const aa::common::DataConstBuffer& b) override {
        if(!isActive())throw aa::error::Error(aa::error::ErrorCode::SSL_WRITE);
        return inner_->encrypt(out,b);
    }
    size_t decrypt(aa::common::Data& out,const aa::common::DataConstBuffer& b) override {
        if(!isActive())throw aa::error::Error(aa::error::ErrorCode::SSL_READ);
        return inner_->decrypt(out,b);
    }
private:
    aa::messenger::ICryptor::Pointer inner_;bool initialized_=false;
};

struct StartupGate {
    enum class Phase { Version, Handshake, Completing, Session, Closed };
    Phase phase=Phase::Version;
    std::weak_ptr<ReceiverSession> receiver;
    bool inputEnabled=false;
    bool admits(const aa::messenger::Message& message) const {
        const auto& b=message.getPayload();if(b.size()<2)return false;
        unsigned id=unsigned(b[0])*256+b[1];
        bool control=message.getChannelId()==aa::messenger::ChannelId::CONTROL;
        bool plain=message.getEncryptionType()==aa::messenger::EncryptionType::PLAIN;
        bool specific=message.getType()==aa::messenger::MessageType::SPECIFIC;
        switch(phase) {
        case Phase::Version:return control && plain && specific && id==2 && b.size()==8;
        case Phase::Handshake:return control && plain && specific && id==3 && b.size()>2 && b.size()<=65538;
        case Phase::Session: {
            if(control) return specific && id!=1 && id!=2 && id!=3 && id!=4 &&
                (!plain || id==12) && (id!=13 || b.size()<=64);
            if(message.getChannelId()==NavigationSession::channel()) {
                const auto owner=receiver.lock();
                return owner && owner->admitsNavigation(message,id);
            }
            if(message.getChannelId()==aa::messenger::ChannelId::INPUT) {
                const auto owner=receiver.lock();
                if(!inputEnabled || !owner || owner->state()!=ReceiverSession::State::Active || plain || b.size()>64)return false;
                return specific ? id==aa::proto::ids::InputChannelMessage::BINDING_REQUEST : id==7;
            }
            if(message.getChannelId()==aa::messenger::ChannelId::AV_INPUT) {
                const auto owner=receiver.lock();
                if(!owner || !owner->microphoneActive() || plain || b.size()>64)return false;
                using AvMessage=aa::proto::ids::AVChannelMessage;
                return specific ? id==AvMessage::SETUP_REQUEST || id==AvMessage::AV_INPUT_OPEN_REQUEST ||
                    id==AvMessage::AV_MEDIA_ACK_INDICATION : id==7;
            }
            const auto index=PcmAudioSession::indexOf(message.getChannelId());
            if(index<PcmAudioSession::Count) {
                const auto owner=receiver.lock();
                if(!owner || !owner->audioActive(index) || plain)return false;
                using AudioMessage=aa::proto::ids::AVChannelMessage;
                if(!specific)return message.getType()==aa::messenger::MessageType::CONTROL && id==7 && b.size()<=64;
                switch(id) {
                case AudioMessage::AV_MEDIA_WITH_TIMESTAMP_INDICATION:
                    return !owner->audioWaitingForSink(index) && b.size()<=10+PcmAudioSession::maxPcmBytes;
                case AudioMessage::AV_MEDIA_INDICATION:
                    return !owner->audioWaitingForSink(index) && b.size()<=2+PcmAudioSession::maxPcmBytes;
                case AudioMessage::SETUP_REQUEST:
                case AudioMessage::START_INDICATION:
                case AudioMessage::STOP_INDICATION:return b.size()<=64;
                default:return false;
                }
            }
            if(message.getChannelId()!=aa::messenger::ChannelId::VIDEO || plain)return false;
            using VideoMessage=aa::proto::ids::AVChannelMessage;
            if(specific && (id==VideoMessage::AV_MEDIA_INDICATION || id==VideoMessage::AV_MEDIA_WITH_TIMESTAMP_INDICATION)) {
                const auto owner=receiver.lock();
                if(owner && owner->videoWaitingForSink())return false;
            }
            return true;
        }
        default:return false;
        }
    }
};

// Validate before Messenger can queue a message on an unarmed service channel.
class StartupGatedInput final:public aa::messenger::IMessageInStream {
public:
    StartupGatedInput(boost::asio::io_service& io,aa::messenger::IMessageInStream::Pointer input,std::shared_ptr<StartupGate> gate)
        :io_(io),input_(std::move(input)),gate_(std::move(gate)) {}
    void startReceive(aa::messenger::ReceivePromise::Pointer promise) override {
        auto p=aa::messenger::ReceivePromise::defer(io_);auto gate=gate_;
        p->then([gate,promise](aa::messenger::Message::Pointer m) {
            if(gate->admits(*m))promise->resolve(std::move(m));
            else promise->reject(aa::error::Error(aa::error::ErrorCode::PARSE_PAYLOAD));
        },[promise](const aa::error::Error& e) {promise->reject(e);});
        input_->startReceive(p);
    }
private:
    boost::asio::io_service& io_;aa::messenger::IMessageInStream::Pointer input_;std::shared_ptr<StartupGate> gate_;
};

class StartupSession final:public std::enable_shared_from_this<StartupSession> {
public:
    enum class State { Idle, SendingVersion, AwaitVersion, Handshaking, Authenticating, Ready, Stopped, Failed };
    using Timeout=boost::asio::steady_timer::duration;
    static constexpr Timeout defaultTimeout() {return std::chrono::seconds(30);}

    StartupSession(boost::asio::io_service& io,aa::messenger::IMessenger::Pointer messenger,
        aa::messenger::ICryptor::Pointer cryptor,std::shared_ptr<StartupGate> gate,
        VideoSession::Sink sink,std::function<void()> closeTransport,ControllerInput controllerInput=ControllerInput::Disabled,
        PcmAudioSession::Sinks audioSinks={},MicrophoneInput microphone=MicrophoneInput::Disabled,
        VideoFocusPolicy videoFocus=VideoFocusPolicy::Disabled,Timeout timeout=defaultTimeout(),
        std::shared_ptr<ClusterNavigation> cluster={},ClusterWireProfile clusterWire=ClusterWireProfile::Disabled)
        :io_(io),strand_(io),deadline_(io),timeout_(timeout),
         messenger_(std::move(messenger)),cryptor_(std::move(cryptor)),gate_(std::move(gate)),
         channel_(std::make_shared<aa::channel::control::ControlServiceChannel>(strand_,messenger_)),
         sink_(std::move(sink)),closeTransport_(std::move(closeTransport)),controllerInput_(controllerInput),
         audioSinks_(std::move(audioSinks)),microphoneMode_(microphone),videoFocus_(videoFocus),
         cluster_(std::move(cluster)),clusterWire_(clusterWire) {
        if(!closeTransport_)throw std::invalid_argument("Transport cleanup required");
        if(timeout_<Timeout::zero())throw std::invalid_argument("Startup timeout must be nonnegative");
        if(clusterWire_!=ClusterWireProfile::Disabled && !cluster_)
            throw std::invalid_argument("Navigation channel requires a cluster model");
    }
    void start() {
        if(state_!=State::Idle) {fail("Startup already started");return;}
        state_=State::SendingVersion;gate_->phase=StartupGate::Phase::Version;
        armDeadline();
        channel_->sendVersionRequest(promise(State::SendingVersion,[](StartupSession& s) {
            s.state_=State::AwaitVersion;s.receive();
        }));
    }
    State state() const {
        if(state_==State::Stopped || state_==State::Failed)return state_;
        if(receiver_) {
            if(receiver_->state()==ReceiverSession::State::Failed)return State::Failed;
            if(receiver_->state()==ReceiverSession::State::Stopped)return State::Stopped;
        }
        return state_;
    }
    std::string failure() const {return receiver_ && !receiver_->failure().empty()?receiver_->failure():failure_;}
    std::shared_ptr<ReceiverSession> receiver() const {return receiver_;}
    size_t handshakeBytes() const {return handshakeBytes_;}
    unsigned handshakeMessages() const {return handshakeMessages_;}
    void expireStartup() {if(state_!=State::Ready && !terminal())fail("Startup deadline expired");}
    void stop() {
        if(terminal())return;
        state_=State::Stopped;gate_->phase=StartupGate::Phase::Closed;
        if(receiver_)receiver_->stop();else {messenger_->stop();close();}
    }
private:
    void armDeadline() {
        deadline_.expires_after(timeout_);
        std::weak_ptr<StartupSession> weak=shared_from_this();
        deadline_.async_wait(strand_.wrap([weak](const boost::system::error_code& error) {
            if(error==boost::asio::error::operation_aborted)return;
            if(auto self=weak.lock()) {
                if(self->state_==State::Ready || self->terminal())return;
                if(error)self->fail("Startup deadline wait failed: "+error.message());
                else self->expireStartup();
            }
        }));
    }
    void cancelDeadline() {
        boost::system::error_code ignored;
        deadline_.cancel(ignored);
    }
    bool terminal() const {return state()==State::Stopped || state()==State::Failed;}
    void close() {
        if(closed_)return;
        closed_=true;gate_->phase=StartupGate::Phase::Closed;
        cancelDeadline();closeTransport_();
    }
    void fail(const std::string& reason) {
        if(terminal())return;
        failure_=reason;state_=State::Failed;gate_->phase=StartupGate::Phase::Closed;
        if(receiver_)receiver_->stop();
        messenger_->stop();close();
    }
    aa::channel::SendPromise::Pointer promise(State expected,std::function<void(StartupSession&)> success) {
        auto p=aa::channel::SendPromise::defer(strand_);std::weak_ptr<StartupSession> weak=shared_from_this();
        p->then([weak,expected,success] {if(auto s=weak.lock())if(!s->terminal() && s->state_==expected)success(*s);},
            [weak](const aa::error::Error& e) {if(auto s=weak.lock())s->fail(e.what());});return p;
    }
    void receive() {
        if(terminal())return;
        auto p=aa::messenger::ReceivePromise::defer(strand_);std::weak_ptr<StartupSession> weak=shared_from_this();
        p->then([weak](aa::messenger::Message::Pointer m) {if(auto s=weak.lock())s->message(std::move(m));},
            [weak](const aa::error::Error& e) {if(auto s=weak.lock())s->fail(e.what());});
        messenger_->enqueueReceive(aa::messenger::ChannelId::CONTROL,p);
    }
    void message(aa::messenger::Message::Pointer m) {
        if(terminal())return;
        if(!gate_->admits(*m)) {fail("Startup envelope rejected");return;}
        const auto& b=m->getPayload();
        try {
            if(state_==State::AwaitVersion) {
                auto u16=[&b](size_t i) {return unsigned(b[i])*256+b[i+1];};
                if(u16(6)!=0) {fail("Peer refused version negotiation");return;}
                const auto peerMinor=u16(4);
                // Keep advertising the SDK's implemented feature level (1.1).
                // A peer can report its preferred legacy version (1.7) separately.
                if(u16(2)!=AASDK_MAJOR || (peerMinor!=AASDK_MINOR && peerMinor!=7)) {
                    fail("Unsupported peer version");return;
                }
                state_=State::Handshaking;gate_->phase=StartupGate::Phase::Handshake;
                cryptor_->init();driveHandshake();
            } else if(state_==State::Handshaking) {
                if(++handshakeMessages_>64 || handshakeBytes_+b.size()-2>1024*1024) {fail("Handshake budget exceeded");return;}
                handshakeBytes_+=b.size()-2;
                cryptor_->writeHandshakeBuffer(aa::common::DataConstBuffer(b.data()+2,b.size()-2));
                driveHandshake();
            } else fail("Unexpected startup state");
        }catch(const aa::error::Error& e) {fail(e.what());}
        catch(const std::exception& e) {fail(e.what());}
    }
    void driveHandshake() {
        bool complete=cryptor_->doHandshake();auto data=cryptor_->readHandshakeBuffer();
        if(handshakeBytes_+data.size()>1024*1024) {fail("Handshake budget exceeded");return;}
        handshakeBytes_+=data.size();
        auto next=[complete](StartupSession& s) {if(complete)s.authenticate();else s.receive();};
        if(!data.empty())channel_->sendHandshake(std::move(data),promise(State::Handshaking,next));
        else next(*this);
    }
    void authenticate() {
        if(!cryptor_->isActive()) {fail("TLS is not active");return;}
        state_=State::Authenticating;gate_->phase=StartupGate::Phase::Completing;
        aa::proto::messages::AuthCompleteIndication auth;auth.set_status(aa::proto::enums::Status::OK);
        channel_->sendAuthComplete(auth,promise(State::Authenticating,[](StartupSession& s) {
            // A queued send callback can reach the strand after the deadline.
            if(boost::asio::steady_timer::clock_type::now()>=s.deadline_.expiry()) {
                s.expireStartup();
                return;
            }
            s.cancelDeadline();
            s.gate_->phase=StartupGate::Phase::Session;s.state_=State::Ready;
            std::weak_ptr<StartupSession> weak=s.shared_from_this();
            s.receiver_=std::make_shared<ReceiverSession>(s.io_,s.messenger_,s.sink_,
                [weak] {if(auto owner=weak.lock())owner->close();},s.controllerInput_,s.audioSinks_,
                s.microphoneMode_,s.videoFocus_,s.cluster_,s.clusterWire_);
            s.gate_->receiver=s.receiver_;
            s.gate_->inputEnabled=s.controllerInput_==ControllerInput::Synthetic;
            s.receiver_->startPostAuthentication();
        }));
    }
    boost::asio::io_service& io_;boost::asio::io_service::strand strand_;
    boost::asio::steady_timer deadline_;Timeout timeout_;
    aa::messenger::IMessenger::Pointer messenger_;aa::messenger::ICryptor::Pointer cryptor_;
    std::shared_ptr<StartupGate> gate_;aa::channel::control::ControlServiceChannel::Pointer channel_;
    VideoSession::Sink sink_;std::function<void()> closeTransport_;std::shared_ptr<ReceiverSession> receiver_;
    ControllerInput controllerInput_;
    PcmAudioSession::Sinks audioSinks_;
    MicrophoneInput microphoneMode_;
    VideoFocusPolicy videoFocus_;
    std::shared_ptr<ClusterNavigation> cluster_;
    ClusterWireProfile clusterWire_;
    State state_=State::Idle;std::string failure_;bool closed_=false;size_t handshakeBytes_=0;unsigned handshakeMessages_=0;
};
}
