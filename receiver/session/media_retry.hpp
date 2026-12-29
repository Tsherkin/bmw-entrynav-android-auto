// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <chrono>
#include <utility>
#include <boost/asio/io_service.hpp>
#include <boost/asio/io_service_strand.hpp>
#include <boost/asio/steady_timer.hpp>
#include <f1x/aasdk/Common/Data.hpp>

namespace entrynav_lab {
namespace aa = f1x::aasdk;

// A sink returning Full preserves its state. The channel retains one bounded
// media packet and can submit the same bytes again without granting credit.
enum class MediaAdmission { Accepted, Full, Rejected };

class MediaRetry {
public:
    explicit MediaRetry(boost::asio::io_service& io):timer_(io) {}
    static constexpr std::chrono::milliseconds timeout() { return std::chrono::milliseconds(250); }

    void retain(uint64_t timestamp,const aa::common::DataConstBuffer& packet) {
        bytes_.assign(packet.cdata,packet.cdata+packet.size);
        timestamp_=timestamp;
        deadline_=Clock::now()+timeout();
    }
    bool pending() const { return !bytes_.empty(); }
    bool expired() const { return Clock::now()>=deadline_; }
    uint64_t timestamp() const { return timestamp_; }
    aa::common::DataConstBuffer bytes() const { return aa::common::DataConstBuffer(bytes_); }

    template<class Callback>
    void wait(boost::asio::io_service::strand& strand,Callback callback) {
        const auto next=Clock::now()+std::chrono::milliseconds(3);
        timer_.expires_at(next<deadline_?next:deadline_);
        timer_.async_wait(strand.wrap(std::move(callback)));
    }
    void clear() {
        bytes_.clear();
        boost::system::error_code ignored;
        timer_.cancel(ignored);
    }

private:
    using Clock=boost::asio::steady_timer::clock_type;
    boost::asio::steady_timer timer_;
    Clock::time_point deadline_;
    aa::common::Data bytes_;
    uint64_t timestamp_=0;
};
}
