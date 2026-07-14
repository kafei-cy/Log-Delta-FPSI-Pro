#pragma once

#include "common/define.h"

#include <chrono>

namespace simulate_ecss {

struct Stats {
    u64 elapsed_ns = 0;
    u64 bytes_sent = 0;
    u64 bytes_received = 0;
    u64 ops = 0;

    void add(u64 sent, u64 received, u64 op_count, std::chrono::nanoseconds elapsed);
    u64 bytes() const;
    double elapsedMs() const;
};

class Scope {
public:
    Scope(Socket &chl, Stats *stats, u64 op_count);
    ~Scope();

private:
    Socket &chl_;
    Stats *stats_;
    u64 op_count_;
    u64 sent_before_;
    u64 recv_before_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace simulate_ecss
