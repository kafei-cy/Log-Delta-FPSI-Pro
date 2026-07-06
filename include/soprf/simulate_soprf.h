#pragma once

#include "common/define.h"

#include <chrono>
#include <vector>

namespace simulate_soprf {

struct Stats {
    u64 elapsed_ns = 0;
    u64 bytes_sent = 0;
    u64 bytes_received = 0;

    void add(u64 sent, u64 received, std::chrono::nanoseconds elapsed);
    u64 bytes() const;
    double elapsedMs() const;
};

block value(const block &key, u64 domain);
block dummyKey(u64 slot, u64 tweak);

std::vector<block> senderEvaluate(Socket &chl,
                                  const std::vector<block> &sender_slot_keys,
                                  Stats *stats = nullptr);

std::vector<block> receiverEvaluate(Socket &chl,
                                    std::vector<block> &receiver_keys,
                                    u64 total_r_size,
                                    Stats *stats = nullptr);

} // namespace simulate_soprf
