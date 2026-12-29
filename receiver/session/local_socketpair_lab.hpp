// SPDX-License-Identifier: GPL-3.0-or-later
// Test-only endpoint for two halves of a private, unnamed Unix socket pair.
#pragma once

#include <vector>

#include <boost/asio/local/connect_pair.hpp>
#include <boost/asio/local/stream_protocol.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <f1x/aasdk/Transport/TCPTransport.hpp>
#include <unistd.h>

namespace entrynav_lab {
namespace aa = f1x::aasdk;
namespace asio = boost::asio;

class LocalStreamEndpoint final : public aa::tcp::ITCPEndpoint,
                                  public std::enable_shared_from_this<LocalStreamEndpoint> {
public:
    explicit LocalStreamEndpoint(asio::io_service& io) : stream(io) {}

    void receive(aa::common::DataBuffer buffer, Promise::Pointer promise) override {
        stream.async_read_some(asio::buffer(buffer.data, buffer.size),
            [self = shared_from_this(), promise = std::move(promise)]
            (const boost::system::error_code& ec, size_t count) {
                complete(ec, count, self->reads, promise);
            });
    }

    void send(aa::common::DataConstBuffer buffer, Promise::Pointer promise) override {
        asio::async_write(stream, asio::buffer(buffer.cdata, buffer.size),
            [self = shared_from_this(), promise = std::move(promise)]
            (const boost::system::error_code& ec, size_t count) {
                complete(ec, count, self->writes, promise);
            });
    }

    void stop() override {
        boost::system::error_code ignored;
        stream.close(ignored);
    }

    asio::posix::stream_descriptor stream;
    std::vector<size_t> reads;
    std::vector<size_t> writes;

private:
    static void complete(const boost::system::error_code& ec, size_t count,
                         std::vector<size_t>& sizes, const Promise::Pointer& promise) {
        using aa::error::Error;
        using aa::error::ErrorCode;
        if (!ec) {
            sizes.push_back(count);
            promise->resolve(count);
            return;
        }
        if (ec == asio::error::operation_aborted) {
            promise->reject(Error(ErrorCode::OPERATION_ABORTED));
            return;
        }
        promise->reject(Error(ErrorCode::TCP_TRANSFER, ec.value()));
    }
};

struct LocalSocketPair {
    explicit LocalSocketPair(asio::io_service& io)
        : first(std::make_shared<LocalStreamEndpoint>(io)),
          second(std::make_shared<LocalStreamEndpoint>(io)) {
        Socket firstSocket(io), secondSocket(io);
        asio::local::connect_pair(firstSocket, secondSocket);
        assignStream(firstSocket, first->stream);
        assignStream(secondSocket, second->stream);
    }

    const std::shared_ptr<LocalStreamEndpoint> first;
    const std::shared_ptr<LocalStreamEndpoint> second;

private:
    using Socket = asio::local::stream_protocol::socket;

    static void assignStream(Socket& socket, asio::posix::stream_descriptor& stream) {
        const auto fd = socket.release();
        boost::system::error_code ec;
        stream.assign(fd, ec);
        if (ec) {
            ::close(fd);
            throw boost::system::system_error(ec);
        }
    }
};
}
