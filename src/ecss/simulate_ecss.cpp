#include "ecss/simulate_ecss.h"

namespace simulate_ecss {

void Stats::add(u64 sent, u64 received, u64 op_count, std::chrono::nanoseconds elapsed)
{
    bytes_sent += sent;
    bytes_received += received;
    ops += op_count;
    elapsed_ns += static_cast<u64>(elapsed.count());
}

u64 Stats::bytes() const
{
    return bytes_sent + bytes_received;
}

double Stats::elapsedMs() const
{
    return static_cast<double>(elapsed_ns) / 1'000'000.0;
}

Scope::Scope(Socket &chl, Stats *stats, u64 op_count)
    : chl_(chl),
      stats_(stats),
      op_count_(op_count),
      sent_before_(stats == nullptr ? 0 : chl.bytesSent()),
      recv_before_(stats == nullptr ? 0 : chl.bytesReceived()),
      start_(std::chrono::steady_clock::now())
{
}

Scope::~Scope()
{
    if (stats_ == nullptr) {
        return;
    }

    auto elapsed = std::chrono::steady_clock::now() - start_;
    stats_->add(chl_.bytesSent() - sent_before_,
                chl_.bytesReceived() - recv_before_,
                op_count_,
                std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed));
}

} // namespace simulate_ecss
