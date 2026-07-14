#pragma once

#include "common/define.h"

#include <chrono>
#include <vector>

namespace simulate_soprf {

struct Stats {
    u64 elapsed_ns = 0;
    u64 bytes_sent = 0;
    u64 bytes_received = 0;
    u64 slots = 0;

    void add(u64 sent, u64 received, u64 slot_count, std::chrono::nanoseconds elapsed);
    u64 bytes() const;
    double elapsedMs() const;
};

block value(const block &key, u64 domain);
block dummyKey(u64 slot, u64 tweak);

void sendReceiverShares(Socket &chl,
                        const std::vector<block> &slot_keys,
                        std::vector<block> &sender_shares,
                        Stats *stats = nullptr);

std::vector<block> receiveReceiverShares(Socket &chl,
                                         u64 share_count,
                                         Stats *stats = nullptr);

} // namespace simulate_soprf
