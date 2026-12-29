// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic rotary and select events. Call on the receiver's io_service thread.
#pragma once
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <aasdk_proto/ButtonCodeEnum.pb.h>
#include <aasdk_proto/ServiceDiscoveryResponseMessage.pb.h>
#include <f1x/aasdk/Error/Error.hpp>
#include <f1x/aasdk/Channel/Input/IInputServiceChannelEventHandler.hpp>
#include <f1x/aasdk/Channel/Input/InputServiceChannel.hpp>

namespace entrynav_lab {
namespace aa = f1x::aasdk;
enum class ControllerInput { Disabled, Synthetic };

class InputSession final : public aa::channel::input::IInputServiceChannelEventHandler,
                           public std::enable_shared_from_this<InputSession> {
public:
    using ErrorSink = std::function<void(const std::string&)>;
    using Key = aa::proto::enums::ButtonCode;

    InputSession(boost::asio::io_service& io, aa::messenger::IMessenger::Pointer messenger, ErrorSink errorSink)
        : strand_(io), channel_(std::make_shared<aa::channel::input::InputServiceChannel>(strand_, std::move(messenger))),
          errorSink_(std::move(errorSink)) {}

    static void advertise(aa::proto::messages::ServiceDiscoveryResponse& response) {
        auto descriptor = response.add_channels();
        descriptor->set_channel_id(static_cast<unsigned>(aa::messenger::ChannelId::INPUT));
        auto input = descriptor->mutable_input_channel();
        input->add_supported_keycodes(Key::SCROLL_WHEEL);
        input->add_supported_keycodes(Key::ENTER);
    }

    void start() { receive(); }
    void stop() { state_ = State::Stopped; }

    bool sendRotary(uint64_t timestamp, int detent) {
        if(state_ != State::Bound || !rotaryBound_ || (detent != -1 && detent != 1)) return false;
        aa::proto::messages::InputEventIndication event;
        event.set_timestamp(timestamp);
        auto relative = event.mutable_relative_input_event()->add_relative_input_events();
        relative->set_scan_code(Key::SCROLL_WHEEL);
        relative->set_delta(detent);
        channel_->sendInputEventIndication(event, promise());
        return true;
    }

    bool sendSelect(uint64_t timestamp, bool pressed) {
        if(state_ != State::Bound || !selectBound_) return false;
        aa::proto::messages::InputEventIndication event;
        event.set_timestamp(timestamp);
        auto button = event.mutable_button_event()->add_button_events();
        button->set_scan_code(Key::ENTER);
        button->set_is_pressed(pressed);
        channel_->sendInputEventIndication(event, promise());
        return true;
    }

    void onChannelOpenRequest(const aa::proto::messages::ChannelOpenRequest& request) override {
        if(state_ == State::Stopped) return;
        if(state_ != State::AwaitOpen || request.channel_id() != static_cast<int>(channel_->getId())) {
            fail("Unexpected input channel open");
            return;
        }
        aa::proto::messages::ChannelOpenResponse reply;
        reply.set_status(aa::proto::enums::Status::OK);
        channel_->sendChannelOpenResponse(reply, promise(State::AwaitBinding));
    }

    void onBindingRequest(const aa::proto::messages::BindingRequest& request) override {
        if(state_ == State::Stopped) return;
        if(state_ != State::AwaitBinding) {
            fail("Unexpected input binding request");
            return;
        }
        const auto& codes = request.scan_codes();
        const bool rotary = std::find(codes.begin(), codes.end(), Key::SCROLL_WHEEL) != codes.end();
        const bool select = std::find(codes.begin(), codes.end(), Key::ENTER) != codes.end();
        const bool valid = !codes.empty() && codes.size() == int(rotary) + int(select);
        rotaryBound_ = valid && rotary;
        selectBound_ = valid && select;
        aa::proto::messages::BindingResponse reply;
        reply.set_status(valid ? aa::proto::enums::Status::OK : aa::proto::enums::Status::FAIL);
        channel_->sendBindingResponse(reply, promise(valid ? State::Bound : State::AwaitBinding));
    }

    void onChannelError(const aa::error::Error& error) override { fail(error.what()); }

private:
    enum class State { AwaitOpen, AwaitBinding, Bound, Stopped };

    void receive() { if(state_ != State::Stopped) channel_->receive(shared_from_this()); }

    void fail(const std::string& reason) {
        if(state_ == State::Stopped) return;
        stop();
        errorSink_(reason);
    }

    // A reply advances the channel only after completion. Event sends have no
    // state transition, but errors follow the same receiver teardown path.
    aa::channel::SendPromise::Pointer promise(State next = State::Stopped) {
        auto result = aa::channel::SendPromise::defer(strand_);
        std::weak_ptr<InputSession> weak = shared_from_this();
        result->then([weak, next] {
            if(next == State::Stopped) return;
            if(auto self = weak.lock()) {
                if(self->state_ == State::Stopped) return;
                self->state_ = next;
                self->receive();
            }
        }, [weak](const aa::error::Error& error) {
            if(auto self = weak.lock()) self->onChannelError(error);
        });
        return result;
    }

    boost::asio::io_service::strand strand_;
    aa::channel::input::InputServiceChannel::Pointer channel_;
    ErrorSink errorSink_;
    State state_ = State::AwaitOpen;
    bool rotaryBound_ = false;
    bool selectBound_ = false;
};
}
