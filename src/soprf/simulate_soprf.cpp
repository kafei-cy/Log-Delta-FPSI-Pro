#include "soprf/simulate_soprf.h"

#include <algorithm>

namespace simulate_soprf {
namespace {

constexpr u64 kNonMatchDelta = 0x9e3779b97f4a7c15ULL;

u64 mix64(u64 x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

void sortUnique(std::vector<block> &keys)
{
    std::stable_sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
}

class ScopedStats {
public:
    ScopedStats(Socket &chl, Stats *stats)
        : chl_(chl),
          stats_(stats),
          sent_before_(stats == nullptr ? 0 : chl.bytesSent()),
          recv_before_(stats == nullptr ? 0 : chl.bytesReceived()),
          start_(std::chrono::steady_clock::now())
    {
    }

    ~ScopedStats()
    {
        if (stats_ == nullptr) {
            return;
        }

        auto elapsed = std::chrono::steady_clock::now() - start_;
        stats_->add(chl_.bytesSent() - sent_before_,
                    chl_.bytesReceived() - recv_before_,
                    std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed));
    }

private:
    Socket &chl_;
    Stats *stats_;
    u64 sent_before_;
    u64 recv_before_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace

void Stats::add(u64 sent, u64 received, std::chrono::nanoseconds elapsed)
{
    bytes_sent += sent;
    bytes_received += received;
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

block value(const block &key, u64 domain)
{
    u64 x = key.mData[0] ^ (key.mData[1] << 17) ^ (key.mData[1] >> 13);
    x ^= domain * 0xd6e8feb86659fd93ULL;
    return block(0, mix64(x));
}

block dummyKey(u64 slot, u64 tweak)
{
    return block(mix64(slot), mix64(slot ^ (tweak * 0xa0761d6478bd642fULL)));
}

std::vector<block> senderEvaluate(Socket &chl,
                                  const std::vector<block> &sender_slot_keys,
                                  Stats *stats)
{
    ScopedStats scoped(chl, stats);

    std::vector<block> sender_output(sender_slot_keys.size());
    coproto::sync_wait(chl.send(sender_slot_keys));
    coproto::sync_wait(chl.recv(sender_output));
    return sender_output;
}

std::vector<block> receiverEvaluate(Socket &chl,
                                    std::vector<block> &receiver_keys,
                                    u64 total_r_size,
                                    Stats *stats)
{
    ScopedStats scoped(chl, stats);

    sortUnique(receiver_keys);

    std::vector<block> sender_slot_keys(total_r_size);
    coproto::sync_wait(chl.recv(sender_slot_keys));

    std::vector<block> sender_output(total_r_size);
    std::vector<block> receiver_output(total_r_size);
    for (u64 i = 0; i < total_r_size; ++i) {
        block receiver_value = value(sender_slot_keys[i], 1);
        receiver_output[i] = receiver_value;

        if (std::binary_search(receiver_keys.begin(), receiver_keys.end(), sender_slot_keys[i])) {
            sender_output[i] = receiver_value;
        } else {
            sender_output[i] = receiver_value ^ block(0, kNonMatchDelta);
        }
    }

    coproto::sync_wait(chl.send(sender_output));
    return receiver_output;
}

} // namespace simulate_soprf
