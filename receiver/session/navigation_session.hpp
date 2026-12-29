// SPDX-License-Identifier: GPL-3.0-or-later
// Opt-in navigation channel for the authenticated local receiver.
#pragma once

#include "cluster_navigation_wire.hpp"
#include <aasdk_proto/ChannelOpenRequestMessage.pb.h>
#include <aasdk_proto/ChannelOpenResponseMessage.pb.h>
#include <aasdk_proto/ServiceDiscoveryResponseMessage.pb.h>
#include <f1x/aasdk/Messenger/IMessenger.hpp>
#include <functional>

namespace entrynav_lab {
namespace aa = f1x::aasdk;

class NavigationSession final : public std::enable_shared_from_this<NavigationSession> {
public:
    using ErrorSink = std::function<void(const std::string&)>;
    using Message = aa::messenger::Message;
    using MessageType = aa::messenger::MessageType;
    static constexpr aa::messenger::ChannelId channel() {
        return static_cast<aa::messenger::ChannelId>(11);
    }

    NavigationSession(boost::asio::io_service::strand& strand, aa::messenger::IMessenger::Pointer messenger,
                      ClusterNavigation& cluster, std::uint64_t projection, ClusterWireProfile profile,
                      ErrorSink failure)
        : strand_(strand), messenger_(std::move(messenger)), wire_(cluster, projection, profile),
          failure_(std::move(failure)), bodyLimit_(ClusterNavigationWire::maxBodyBytesFor(profile)) {}

    static void advertise(aa::proto::messages::ServiceDiscoveryResponse& discovery) {
        auto* descriptor = discovery.add_channels();
        descriptor->set_channel_id(static_cast<unsigned>(channel()));
        auto* navigation = descriptor->mutable_navigation_channel();
        navigation->set_minimum_interval_ms(1000);
        navigation->set_type(1); // TURN_BY_TURN, without an image configuration
    }

    bool admits(const Message& message, unsigned id) const {
        if (message.getEncryptionType() != aa::messenger::EncryptionType::ENCRYPTED) return false;
        if (message.getType() == MessageType::CONTROL)
            return state_ == State::AwaitOpen && id == 7 && message.getPayload().size() <= 64;
        return state_ == State::Ready && id >= 0x8003 && id <= 0x8008 &&
               message.getPayload().size() <= 2 + bodyLimit_;
    }

    void start() { receive(); }

    void setProjectedFocus(bool projected) {
        projected_ = projected;
        if (!projected_) wire_.reset();
    }

    void stop(bool graceful) {
        if (state_ == State::Stopped) return;
        const bool notify = graceful && state_ == State::Ready;
        state_ = State::Stopped;
        setProjectedFocus(false);
        if (notify) send(makeMessage(0x8002, MessageType::SPECIFIC), {});
    }

private:
    enum class State { AwaitOpen, Opening, Ready, Stopped };

    static Message::Pointer makeMessage(std::uint16_t id, MessageType type) {
        auto message = std::make_shared<Message>(channel(), aa::messenger::EncryptionType::ENCRYPTED, type);
        message->insertPayload(aa::common::Data{static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(id)});
        return message;
    }

    void receive() {
        auto promise = aa::messenger::ReceivePromise::defer(strand_);
        std::weak_ptr<NavigationSession> weak = shared_from_this();
        promise->then([weak](Message::Pointer message) {
            if (auto self = weak.lock()) self->onMessage(*message);
        }, [weak](const aa::error::Error& error) {
            if (auto self = weak.lock()) self->fail(error.what());
        });
        messenger_->enqueueReceive(channel(), std::move(promise));
    }

    void send(Message::Pointer message, std::function<void(NavigationSession&)> completed) {
        auto promise = aa::messenger::SendPromise::defer(strand_);
        std::weak_ptr<NavigationSession> weak = shared_from_this();
        promise->then([weak, completed] {
            if (auto self = weak.lock())
                if (self->state_ != State::Stopped && completed) completed(*self);
        }, [weak](const aa::error::Error& error) {
            if (auto self = weak.lock()) self->fail(error.what());
        });
        messenger_->enqueueSend(std::move(message), std::move(promise));
    }

    void onMessage(const Message& message) {
        if (state_ == State::Stopped) return;
        const auto& payload = message.getPayload();
        if (payload.size() < 2) {
            fail("Truncated navigation envelope");
            return;
        }
        const unsigned id = unsigned(payload[0]) * 256 + payload[1];
        if (!admits(message, id)) {
            fail("Unexpected navigation message");
            return;
        }
        if (state_ == State::AwaitOpen) {
            aa::proto::messages::ChannelOpenRequest request;
            if (!request.ParseFromArray(payload.data() + 2, payload.size() - 2) ||
                request.channel_id() != static_cast<int>(channel())) {
                fail("Incorrect navigation channel open");
                return;
            }
            state_ = State::Opening;
            aa::proto::messages::ChannelOpenResponse reply;
            reply.set_status(aa::proto::enums::Status::OK);
            auto response = makeMessage(8, MessageType::CONTROL);
            response->insertPayload(reply);
            send(std::move(response), [](NavigationSession& session) {
                session.send(makeMessage(0x8001, MessageType::SPECIFIC), [](NavigationSession& started) {
                    started.state_ = State::Ready;
                    started.receive();
                });
            });
            return;
        }
        if (projected_)
            wire_.receive(id, payload.data() + 2, payload.size() - 2, ClusterNavigation::Clock::now());
        receive();
    }

    void fail(const std::string& reason) {
        if (state_ == State::Stopped) return;
        stop(false);
        failure_(reason);
    }

    boost::asio::io_service::strand& strand_;
    aa::messenger::IMessenger::Pointer messenger_;
    ClusterNavigationWire wire_;
    ErrorSink failure_;
    const std::size_t bodyLimit_;
    State state_ = State::AwaitOpen;
    bool projected_ = false;
};
} // namespace entrynav_lab
