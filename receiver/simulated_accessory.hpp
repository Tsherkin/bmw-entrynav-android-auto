// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <boost/asio/posix/stream_descriptor.hpp>
#include <f1x/aasdk/Transport/USBTransport.hpp>
#include <sys/socket.h>

// Exercise the SDK's actual USBTransport while replacing the accessory and
// its two bulk endpoints with one inherited, full-duplex Unix socket.
class SimulatedAccessory final : public f1x::aasdk::usb::IAOAPDevice {
    using Stream = boost::asio::posix::stream_descriptor;
    using Buffer = f1x::aasdk::common::DataBuffer;
    using Error = f1x::aasdk::error::Error;
    using Code = f1x::aasdk::error::ErrorCode;

    class Endpoint final : public f1x::aasdk::usb::IUSBEndpoint {
        Stream& stream;
        bool input;
    public:
        size_t transfers = 0, partial = 0;
        Endpoint(Stream& s, bool in) : stream(s), input(in) {}
        uint8_t getAddress() override { return input ? 0x81 : 0x02; }
        f1x::aasdk::usb::DeviceHandle getDeviceHandle() const override { return {}; }
        void cancelTransfers() override {
            boost::system::error_code ignored;
            stream.close(ignored);
        }
        void controlTransfer(Buffer, uint32_t, Promise::Pointer p) override {
            p->reject(Error(Code::USB_INVALID_TRANSFER_METHOD));
        }
        void interruptTransfer(Buffer, uint32_t, Promise::Pointer p) override {
            p->reject(Error(Code::USB_INVALID_TRANSFER_METHOD));
        }
        void bulkTransfer(Buffer b, uint32_t, Promise::Pointer p) override {
            auto done = [this, p, requested = b.size](boost::system::error_code ec, size_t n) {
                if (ec || !n) {
                    const auto code = ec == boost::asio::error::operation_aborted ?
                        Code::OPERATION_ABORTED : Code::USB_TRANSFER;
                    p->reject(Error(code, ec.value()));
                    return;
                }
                ++transfers;
                if (n < requested) ++partial;
                p->resolve(n);
            };
            // Deliberately split packets in both directions, including TLS.
            auto chunk = boost::asio::buffer(b.data, std::min<size_t>(b.size, input ? 509 : 37));
            if (input) stream.async_read_some(chunk, done);
            else stream.async_write_some(chunk, done);
        }
    };
    Stream stream;
public:
    Endpoint in, out;
    SimulatedAccessory(boost::asio::io_service& io, int fd)
        : stream(io), in(stream, true), out(stream, false) {
        sockaddr_storage addr{};
        socklen_t len = sizeof(addr);
        int type = 0;
        socklen_t size = sizeof(type);
        if (getpeername(fd, reinterpret_cast<sockaddr*>(&addr), &len) ||
            addr.ss_family != AF_UNIX || getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size) ||
            type != SOCK_STREAM) throw std::invalid_argument("Expected a connected local stream");
        stream.assign(fd);
    }
    Endpoint& getInEndpoint() override { return in; }
    Endpoint& getOutEndpoint() override { return out; }
};
