// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic phone for an inherited, private Unix socket. No device discovery.
#include "startup_session.hpp"
#include "tls_memory_lab.hpp"
#include "local_socketpair_lab.hpp"
#include <f1x/aasdk/Messenger/Messenger.hpp>
#include <f1x/aasdk/Messenger/MessageInStream.hpp>
#include <f1x/aasdk/Messenger/MessageOutStream.hpp>
#include <csignal>
#include <fstream>
#include <iostream>
#include <sys/socket.h>

using namespace entrynav_lab;
namespace msg = aa::proto::messages;
namespace wire = aa::messenger;
using Channel = wire::ChannelId;
using Message = wire::Message;
using Key = InputSession::Key;
using Focus = aa::proto::enums::VideoFocusMode;
using Clock = std::chrono::steady_clock;
using Status = aa::proto::enums::Status;

class Peer {
    asio::io_service io;
    std::shared_ptr<LocalStreamEndpoint> endpoint = std::make_shared<LocalStreamEndpoint>(io);
    std::shared_ptr<PeerTLS> tls;
    wire::IMessenger::Pointer messenger;
    bool expectInput;
    unsigned inputs = 0;
    unsigned focusReplies = 0;

    static void failed(const aa::error::Error& e) { throw std::runtime_error(e.what()); }

    void send(Channel channel, uint16_t id, const Data& body, bool encrypted = true) {
        const auto encryption = encrypted ? wire::EncryptionType::ENCRYPTED : wire::EncryptionType::PLAIN;
        const auto kind = id == 7 ? wire::MessageType::CONTROL : wire::MessageType::SPECIFIC;
        auto packet = std::make_shared<Message>(channel, encryption, kind);
        packet->insertPayload(Data{uint8_t(id >> 8), uint8_t(id)});
        packet->insertPayload(body);
        auto sent = wire::SendPromise::defer(io);
        sent->then([] {}, failed);
        messenger->enqueueSend(packet, sent);
    }

    template<class P> void sendProto(Channel channel, uint16_t id, const P& proto) {
        std::string bytes;
        require(proto.SerializeToString(&bytes), "Cannot serialize message");
        send(channel, id, Data(bytes.begin(), bytes.end()));
    }

    // Keep servicing other channels while waiting for one specific reply.
    Message::Pointer receive(Channel channel) {
        Message::Pointer reply;
        auto pending = wire::ReceivePromise::defer(io);
        pending->then([&reply](Message::Pointer m) { reply = std::move(m); }, failed);
        messenger->enqueueReceive(channel, pending);
        const auto deadline = Clock::now() + std::chrono::seconds(5);
        io.restart();
        while (!reply) {
            require(io.run_one_until(deadline) != 0, "Reply timeout");
        }
        require(reply->getChannelId() == channel, "Unexpected channel");
        return reply;
    }

    static uint16_t messageId(const Message& m, bool encrypted) {
        const auto& b = m.getPayload();
        require(b.size() >= 2, "Missing message ID");
        require(m.getEncryptionType() == (encrypted ? wire::EncryptionType::ENCRYPTED :
                wire::EncryptionType::PLAIN), "Wrong encryption state");
        return uint16_t(b[0]) * 256 + b[1];
    }

    template<class P> static P parse(const Message& m, uint16_t id, bool encrypted = true) {
        require(messageId(m, encrypted) == id, "Unexpected message ID");
        const auto& b = m.getPayload();
        P proto;
        require(proto.ParseFromArray(b.data() + 2, b.size() - 2), "Invalid reply");
        return proto;
    }

    void authenticate() {
        auto version = receive(Channel::CONTROL);
        require(messageId(*version, false) == 1 && version->getPayload() == Data({0,1,0,1,0,1}),
                "Expected lab version 1.1");
        send(Channel::CONTROL, 2, {0,1,0,1,0,0}, false);
        for (unsigned round = 0; round < 64; ++round) {
            auto m = receive(Channel::CONTROL);
            const auto id = messageId(*m, false);
            if (id == 4) {
                auto auth = parse<msg::AuthCompleteIndication>(*m, 4, false);
                require(auth.status() == Status::OK && tls->isActive() && tls->verifiedClient(),
                        "Receiver authentication failed");
                return;
            }
            const auto& b = m->getPayload();
            require(id == 3 && b.size() > 2, "Expected TLS handshake");
            tls->writeHandshakeBuffer(aa::common::DataConstBuffer(b.data() + 2, b.size() - 2));
            tls->doHandshake();
            auto output = tls->readHandshakeBuffer();
            if (!output.empty()) send(Channel::CONTROL, 3, output, false);
        }
        throw std::runtime_error("Too many handshake rounds");
    }

    void openChannel(Channel channel) {
        msg::ChannelOpenRequest request;
        request.set_channel_id(static_cast<int>(channel));
        sendProto(channel, 7, request);
        require(parse<msg::ChannelOpenResponse>(*receive(channel), 8).status() == Status::OK,
                "Channel open failed");
    }

    void listenForInput() {
        auto pending = wire::ReceivePromise::defer(io);
        pending->then([this](Message::Pointer m) {
            const auto event = parse<msg::InputEventIndication>(*m, 0x8001);
            const auto& moves = event.relative_input_event();
            const auto& buttons = event.button_event();
            if (event.has_relative_input_event()) {
                require(!event.has_button_event() && moves.relative_input_events_size() == 1,
                        "Malformed rotary input");
                const auto& move = moves.relative_input_events(0);
                require(move.scan_code() == Key::SCROLL_WHEEL &&
                        (move.delta() == 1 || move.delta() == -1), "Invalid rotary input");
                require(!expectInput || (inputs == 0 && move.delta() == 1), "Unexpected scroll");
                std::cout << "peer received scroll " << move.delta() << std::endl;
            } else {
                require(buttons.button_events_size() == 1 &&
                        buttons.button_events(0).scan_code() == Key::ENTER, "Invalid select input");
                const bool down = buttons.button_events(0).is_pressed();
                require(!expectInput || inputs == (down ? 1u : 2u), "Unexpected select state");
                std::cout << "peer received select " << (down ? "press" : "release") << std::endl;
            }
            ++inputs;
            listenForInput();
        }, failed);
        messenger->enqueueReceive(Channel::INPUT, pending);
    }

    void videoFocus(int display, Focus::Enum requested, Focus::Enum expected) {
        msg::VideoFocusRequest request;
        request.set_disp_index(display);
        request.set_focus_mode(requested);
        sendProto(Channel::VIDEO, 0x8007, request);
        const auto reply = parse<msg::VideoFocusIndication>(*receive(Channel::VIDEO), 0x8008);
        require(reply.focus_mode() == expected && !reply.unrequested(), "Unexpected video focus reply");
        ++focusReplies;
    }

    void setup() {
        authenticate();
        msg::ServiceDiscoveryRequest discovery;
        discovery.set_device_name("EntryNav synthetic peer");
        sendProto(Channel::CONTROL, 5, discovery);
        const auto catalog = parse<msg::ServiceDiscoveryResponse>(*receive(Channel::CONTROL), 6);
        require(catalog.channels_size() == 2 && catalog.channels(0).has_av_channel() &&
                catalog.channels(1).has_input_channel(), "Expected video and input");
        openChannel(Channel::INPUT);
        msg::BindingRequest bind;
        bind.add_scan_codes(Key::SCROLL_WHEEL);
        bind.add_scan_codes(Key::ENTER);
        sendProto(Channel::INPUT, 0x8002, bind);
        require(parse<msg::BindingResponse>(*receive(Channel::INPUT), 0x8003).status() == Status::OK,
                "Binding failed");
        listenForInput();
        openChannel(Channel::VIDEO);
        msg::AVChannelSetupRequest config;
        config.set_config_index(0);
        sendProto(Channel::VIDEO, 0x8000, config);
        const auto reply = parse<msg::AVChannelSetupResponse>(*receive(Channel::VIDEO), 0x8003);
        require(reply.media_status() == aa::proto::enums::AVChannelSetupStatus::OK &&
                reply.max_unacked() == 1, "Video setup failed");
        videoFocus(1, Focus::FOCUSED, Focus::UNFOCUSED);
        videoFocus(0, Focus::FOCUSED, Focus::FOCUSED);
        msg::AVChannelStartIndication start;
        start.set_config(0);
        start.set_session(42);
        sendProto(Channel::VIDEO, 0x8001, start);
    }

public:
    Peer(int fd, const char* cert, const char* key, bool checkInput)
        : tls(std::make_shared<PeerTLS>(cert, key)), expectInput(checkInput) {
        sockaddr_storage address{};
        int type = 0;
        socklen_t len = sizeof(address), size = sizeof(type);
        require(getpeername(fd, reinterpret_cast<sockaddr*>(&address), &len) == 0 &&
                address.ss_family == AF_UNIX && getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size) == 0 &&
                type == SOCK_STREAM, "Expected a connected local stream");
        endpoint->stream.assign(fd);
        auto transport = std::make_shared<aa::transport::TCPTransport>(io, endpoint);
        messenger = std::make_shared<wire::Messenger>(io,
            std::make_shared<wire::MessageInStream>(io, transport, tls),
            std::make_shared<wire::MessageOutStream>(io, transport, tls));
    }

    void run(const Data& video) {
        // The generated Annex B stream has one access unit delimiter per frame.
        const Data aud{0,0,0,1,9};
        auto frame = video.begin();
        require(video.size() > aud.size() && std::equal(aud.begin(), aud.end(), frame),
                "Expected x264 fixture with AUDs");
        // Locate the midpoint by frame count because compressed frame sizes vary.
        auto nextFrame = [&](Data::const_iterator pos) {
            return std::search(pos + aud.size(), video.end(), aud.begin(), aud.end());
        };
        unsigned total = 0;
        for (auto pos = frame; pos != video.end(); pos = nextFrame(pos)) ++total;
        require(total >= 2, "Need at least two frames to exercise video focus");
        setup();
        unsigned frames = 0;
        const auto start = Clock::now();
        while (frame != video.end()) {
            const auto next = nextFrame(frame);
            send(Channel::VIDEO, 1, Data(frame, next));
            const auto ack = parse<msg::AVMediaAckIndication>(*receive(Channel::VIDEO), 0x8004);
            require(ack.session() == 42 && ack.value() == 1, "Invalid video ACK");
            frame = next;
            ++frames;
            if (frames == total / 2) {
                videoFocus(0, Focus::UNFOCUSED, Focus::UNFOCUSED);
                videoFocus(0, Focus::FOCUSED, Focus::FOCUSED);
            }
            io.restart();
            io.run_until(start + std::chrono::microseconds(1000000LL * frames / 30));
        }
        videoFocus(0, Focus::UNFOCUSED, Focus::UNFOCUSED);
        require(focusReplies == 5, "Missing video focus replies");
        sendProto(Channel::CONTROL, 15, msg::ShutdownRequest{});
        parse<msg::ShutdownResponse>(*receive(Channel::CONTROL), 16);
        require(!expectInput || inputs == 3, "Missing scroll or select events");
        std::cout << "peer verified " << frames << " video ACKs, " << inputs
                  << " input events, " << focusReplies << " focus replies and encrypted shutdown" << std::endl;
    }
};

int main(int argc, char** argv) {
    try {
        require(argc == 5 || (argc == 6 && std::string(argv[5]) == "--expect-input"),
                "Usage: peer FD CERT KEY H264 [--expect-input]");
        std::signal(SIGPIPE, SIG_IGN);
        std::ifstream file(argv[4], std::ios::binary | std::ios::ate);
        const auto size = file.tellg();
        require(size > 0 && size <= 128 * 1024 * 1024, "Missing or oversized fixture");
        Data video(static_cast<size_t>(size));
        require(bool(file.seekg(0).read(reinterpret_cast<char*>(video.data()), size)), "Fixture read failed");
        Peer(std::stoi(argv[1]), argv[2], argv[3], argc == 6).run(video);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "peer failed: " << e.what() << '\n';
        return 1;
    }
}
