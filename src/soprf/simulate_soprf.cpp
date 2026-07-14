#include "soprf/simulate_soprf.h"

namespace simulate_soprf {
namespace {

u64 mix64(u64 x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

class ScopedStats {
public:
    ScopedStats(Socket &chl, Stats *stats, u64 slot_count)
        : chl_(chl),
          stats_(stats),
          slot_count_(slot_count),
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
                    slot_count_,
                    std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed));
    }

private:
    Socket &chl_;
    Stats *stats_;
    u64 slot_count_;
    u64 sent_before_;
    u64 recv_before_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace

void Stats::add(u64 sent, u64 received, u64 slot_count, std::chrono::nanoseconds elapsed)
{
    bytes_sent += sent;
    bytes_received += received;
    slots += slot_count;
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

void sendReceiverShares(Socket &chl,
                        const std::vector<block> &slot_keys,
                        std::vector<block> &sender_shares,
                        Stats *stats)
{
    ScopedStats scoped(chl, stats, slot_keys.size());

    sender_shares.resize(slot_keys.size());
    std::vector<block> receiver_shares(slot_keys.size());
    for (u64 i = 0; i < slot_keys.size(); ++i) {
        sender_shares[i] = value(slot_keys[i], 2);
        receiver_shares[i] = value(slot_keys[i], 1) - sender_shares[i];
    }

    coproto::sync_wait(chl.send(receiver_shares));
}

std::vector<block> receiveReceiverShares(Socket &chl,
                                         u64 share_count,
                                         Stats *stats)
{
    ScopedStats scoped(chl, stats, share_count);

    std::vector<block> receiver_shares(share_count);
    coproto::sync_wait(chl.recv(receiver_shares));
    return receiver_shares;
}

} // namespace simulate_soprf
