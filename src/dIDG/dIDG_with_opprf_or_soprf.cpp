#include "dIDG/dIDG_with_opprf_or_soprf.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>

#include <absl/container/flat_hash_map.h>

using namespace oc;

u64 separate_empty_bin_tip = 0xFFFFFFFFFFFFFFFF;

namespace {

constexpr size_t kMaxCachedPrefixes = 128;
DIdgMode g_didg_mode = DIdgMode::Legacy;

block separateLiKeyDomain()
{
    return block(0x5345504c494b4559ULL, 0x6c6f6764656c7461ULL);
}

block separateLpKeyDomain()
{
    return block(0x5345504c504b4559ULL, 0x6c6f6764656c7461ULL);
}

bool sameBlock(const block &lhs, const block &rhs)
{
    return lhs.mData[0] == rhs.mData[0] && lhs.mData[1] == rhs.mData[1];
}

struct BlockHash {
    static u64 mix(u64 x)
    {
        x += 0x9e3779b97f4a7c15ULL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    }

    size_t operator()(const block &b) const noexcept
    {
        return static_cast<size_t>(mix(b.mData[0]) ^ (mix(b.mData[1]) << 1));
    }
};

struct BlockEqual {
    bool operator()(const block &lhs, const block &rhs) const noexcept
    {
        return sameBlock(lhs, rhs);
    }
};

using KeyValueTable = absl::flat_hash_map<block, block, BlockHash, BlockEqual>;

struct LpIntervalPrefixCacheEntry {
    std::array<block, kMaxCachedPrefixes> prefixes;
    std::array<u64, kMaxCachedPrefixes> distances;
    u8 size = 0;
};

struct LiIntervalPrefixCacheEntry {
    std::array<block, kMaxCachedPrefixes> prefixes;
    u8 size = 0;
};

class DIdgKeyBuilder {
public:
    void resetBase(const block &id, u32 alpha)
    {
        alpha_ = alpha;
        li_base_state_ = oc::mAesFixedKey.hashBlock(separateLiKeyDomain() ^ id);
        lp_base_state_ = oc::mAesFixedKey.hashBlock(separateLpKeyDomain() ^ id);
    }

    void setDimension(u64 dimension_index)
    {
        block dimension_alpha = block(dimension_index, alpha_);
        li_dimension_state_ = oc::mAesFixedKey.hashBlock(li_base_state_ ^ dimension_alpha);
        lp_dimension_state_ = oc::mAesFixedKey.hashBlock(lp_base_state_ ^ dimension_alpha);
    }

    block hashLiPrefix(const block &prefix) const
    {
        return oc::mAesFixedKey.hashBlock(li_dimension_state_ ^ prefix);
    }

    block lpComponentState(u32 sigma, u32 component) const
    {
        return oc::mAesFixedKey.hashBlock(lp_dimension_state_ ^ block(sigma, component));
    }

    block hashLpPrefix(const block &component_state, const block &prefix) const
    {
        return oc::mAesFixedKey.hashBlock(component_state ^ prefix);
    }

private:
    u32 alpha_ = 0;
    block li_base_state_ = oc::ZeroBlock;
    block lp_base_state_ = oc::ZeroBlock;
    block li_dimension_state_ = oc::ZeroBlock;
    block lp_dimension_state_ = oc::ZeroBlock;
};

void insertStrict(KeyValueTable &table, const block &key, const block &value)
{
    auto [it, inserted] = table.emplace(key, value);
    if (!inserted && !sameBlock(it->second, value)) {
        throw std::runtime_error("duplicate OPPRF/sOPRF key has different values");
    }
}

u32 liFullPrefixSize(u32 delta)
{
    return static_cast<u32>(std::floor(std::log2(2.0 * delta + 1.0))) + 1;
}

u64 dIDGLocalMapQuerySlots(u32 numElements_m, u32 dimension, u32 delta, bool use_sparse_prefix)
{
    const u32 prefixes_size = use_sparse_prefix ? prefix_sparse_size(delta) : liFullPrefixSize(delta);
    return static_cast<u64>(numElements_m) * dimension * prefixes_size;
}

block localMapKeyFor(u32 dimension_index, const block &prefix)
{
    const block domain = oc::mAesFixedKey.hashBlock(block(0x4c4d444947ULL, 0x50524f544fULL));
    const block dim_state = oc::mAesFixedKey.hashBlock(domain ^ block(dimension_index, 0x44494dULL));
    return oc::mAesFixedKey.hashBlock(dim_state ^ prefix);
}

struct LocalMapBuildResult {
    std::vector<block> receiver_ids;
    KeyValueTable table;
};

LocalMapBuildResult buildReceiverLocalMapDIDG(u32 numElements_n,
                                              u32 delta,
                                              u32 dimension,
                                              const std::vector<u64> &input_set,
                                              bool use_sparse_prefix)
{
    PRNG prng(sysRandomSeed());
    LocalMapBuildResult result;
    result.receiver_ids.assign(numElements_n, oc::ZeroBlock);
    result.table.reserve(static_cast<size_t>(numElements_n) * dimension * 4);

    std::vector<block> prefixes;
    for (u32 k = 0; k < dimension; ++k) {
        std::vector<std::pair<u64, u64>> intervals;
        intervals.reserve(numElements_n);
        for (u32 i = 0; i < numElements_n; ++i) {
            const u64 x = input_set[static_cast<u64>(i) * dimension + k];
            const u64 start = (x > delta) ? (x - delta) : 0;
            const u64 end = x + delta;
            intervals.emplace_back(start, end);
        }
        std::sort(intervals.begin(), intervals.end());

        std::vector<std::pair<u64, u64>> merged;
        merged.reserve(intervals.size());
        for (const auto &interval : intervals) {
            if (!merged.empty() && interval.first <= merged.back().second) {
                merged.back().second = std::max(merged.back().second, interval.second);
            } else {
                merged.push_back(interval);
            }
        }

        std::vector<block> interval_values(merged.size());
        for (auto &value : interval_values) {
            value = prng.get<block>();
        }

        for (u32 i = 0; i < numElements_n; ++i) {
            const u64 x = input_set[static_cast<u64>(i) * dimension + k];
            auto it = std::lower_bound(
                merged.begin(), merged.end(), x,
                [](const std::pair<u64, u64> &interval, u64 value) {
                    return interval.second < value;
                });
            if (it == merged.end() || it->first > x) {
                throw std::runtime_error("local-map dIDG receiver interval lookup failed");
            }
            const size_t interval_index = static_cast<size_t>(it - merged.begin());
            result.receiver_ids[i] = result.receiver_ids[i] ^ interval_values[interval_index];
        }

        for (size_t interval_index = 0; interval_index < merged.size(); ++interval_index) {
            prefixes.clear();
            if (use_sparse_prefix) {
                prefix_trie_sparse(merged[interval_index].first, merged[interval_index].second, delta, prefixes);
            } else {
                prefix_trie(merged[interval_index].first, merged[interval_index].second, prefixes);
            }

            for (const block &prefix : prefixes) {
                insertStrict(result.table,
                             localMapKeyFor(k, prefix),
                             interval_values[interval_index]);
            }
        }
    }

    return result;
}

void sendLocalMapTable(Socket &chl,
                       const KeyValueTable &table,
                       u64 ecss_ops,
                       simulate_ecss::Stats *ecss_stats)
{
    std::vector<block> keys;
    std::vector<block> values;
    keys.reserve(table.size());
    values.reserve(table.size());
    for (const auto &entry : table) {
        keys.push_back(entry.first);
        values.push_back(entry.second);
    }

    simulate_ecss::Scope scope(chl, ecss_stats, ecss_ops);
    const u64 table_size = keys.size();
    coproto::sync_wait(chl.send(table_size));
    coproto::sync_wait(chl.send(keys));
    coproto::sync_wait(chl.send(values));
}

KeyValueTable recvLocalMapTable(Socket &chl,
                                u64 ecss_ops,
                                simulate_ecss::Stats *ecss_stats)
{
    simulate_ecss::Scope scope(chl, ecss_stats, ecss_ops);

    u64 table_size = 0;
    coproto::sync_wait(chl.recv(table_size));

    std::vector<block> keys(table_size);
    std::vector<block> values(table_size);
    coproto::sync_wait(chl.recv(keys));
    coproto::sync_wait(chl.recv(values));

    KeyValueTable table;
    table.reserve(table_size);
    for (u64 i = 0; i < table_size; ++i) {
        insertStrict(table, keys[i], values[i]);
    }
    return table;
}

void dIDGLocalMapSender(u32 numElements_m,
                        u32 delta,
                        u32 dimension,
                        Socket &chl,
                        std::vector<u64> &input_set,
                        std::vector<block> &id_Q,
                        simulate_ecss::Stats *ecss_stats,
                        bool use_sparse_prefix)
{
    PRNG prng(sysRandomSeed());
    const u64 ecss_ops = dIDGLocalMapQuerySlots(numElements_m, dimension, delta, use_sparse_prefix);
    KeyValueTable table = recvLocalMapTable(chl, ecss_ops, ecss_stats);

    id_Q.assign(numElements_m, oc::ZeroBlock);
    std::vector<block> prefixes;
    for (u32 i = 0; i < numElements_m; ++i) {
        for (u32 k = 0; k < dimension; ++k) {
            const u64 x = input_set[static_cast<u64>(i) * dimension + k];
            prefixes.clear();
            if (use_sparse_prefix) {
                prefix_path_sparse(x, delta, prefixes);
            } else {
                prefix_path(x, delta, prefixes);
            }

            bool found = false;
            block selected = oc::ZeroBlock;
            for (const block &prefix : prefixes) {
                auto it = table.find(localMapKeyFor(k, prefix));
                if (it == table.end()) {
                    continue;
                }
                if (found && !sameBlock(selected, it->second)) {
                    throw std::runtime_error("local-map dIDG sender found conflicting interval values");
                }
                selected = it->second;
                found = true;
            }

            if (!found) {
                selected = prng.get<block>();
            }
            id_Q[i] = id_Q[i] ^ selected;
        }
    }
}

void dIDGLocalMapReceiver(u32 numElements_m,
                          u32 numElements_n,
                          u32 delta,
                          u32 dimension,
                          Socket &chl,
                          std::vector<u64> &input_set,
                          std::vector<block> &id_W,
                          u64 &receiver_soprf_num,
                          simulate_ecss::Stats *ecss_stats,
                          bool use_sparse_prefix)
{
    LocalMapBuildResult local_map =
        buildReceiverLocalMapDIDG(numElements_n, delta, dimension, input_set, use_sparse_prefix);

    receiver_soprf_num = local_map.table.size();
    id_W = std::move(local_map.receiver_ids);

    const u64 ecss_ops = dIDGLocalMapQuerySlots(numElements_m, dimension, delta, use_sparse_prefix);
    sendLocalMapTable(chl, local_map.table, ecss_ops, ecss_stats);
}

void buildDIDGIdsSender(u32 numElements_m,
                        u32 numElements_n,
                        u32 delta,
                        u32 dimension,
                        Socket &chl,
                        std::vector<u64> &input_set,
                        std::vector<block> &id_Q,
                        simulate_soprf::Stats *soprf_stats,
                        simulate_ecss::Stats *ecss_stats,
                        bool use_sparse_prefix)
{
    if (currentDIDGMode() == DIdgMode::LocalMap) {
        dIDGLocalMapSender(numElements_m, delta, dimension, chl, input_set, id_Q, ecss_stats, use_sparse_prefix);
    } else {
        dIDGSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q, soprf_stats, ecss_stats);
    }
}

void buildDIDGIdsReceiver(u32 numElements_m,
                          u32 numElements_n,
                          u32 delta,
                          u32 dimension,
                          Socket &chl,
                          std::vector<u64> &input_set,
                          std::vector<block> &id_W,
                          u64 &receiver_soprf_num,
                          simulate_soprf::Stats *soprf_stats,
                          simulate_ecss::Stats *ecss_stats,
                          bool use_sparse_prefix)
{
    if (currentDIDGMode() == DIdgMode::LocalMap) {
        dIDGLocalMapReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num, ecss_stats, use_sparse_prefix);
    } else {
        dIDGReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num, soprf_stats, ecss_stats);
    }
}

void deduplicateKeyValuePairs(std::vector<block> &keys, std::vector<block> &values)
{
    if (keys.size() != values.size()) {
        throw std::runtime_error("dedup key/value size mismatch");
    }

    KeyValueTable table;
    table.reserve(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) {
        insertStrict(table, keys[i], values[i]);
    }

    keys.clear();
    values.clear();
    keys.reserve(table.size());
    values.reserve(table.size());
    for (const auto &entry : table) {
        keys.push_back(entry.first);
        values.push_back(entry.second);
    }
}

void exportKeyValueTable(const KeyValueTable &table, std::vector<block> &keys, std::vector<block> &values)
{
    keys.clear();
    values.clear();
    keys.reserve(table.size());
    values.reserve(table.size());
    for (const auto &entry : table) {
        keys.push_back(entry.first);
        values.push_back(entry.second);
    }
}

void fillLiIntervalPrefixCacheEntry(u64 w_item,
                                    u32 delta,
                                    bool use_sparse_prefix,
                                    std::vector<block> &scratch,
                                    LiIntervalPrefixCacheEntry &entry)
{
    scratch.clear();
    const u64 start = (w_item > delta) ? (w_item - delta) : 0;
    const u64 end = w_item + delta;
    if (use_sparse_prefix) {
        prefix_trie_sparse(start, end, delta, scratch);
    } else {
        prefix_trie(start, end, scratch);
    }

    if (scratch.size() > entry.prefixes.size()) {
        throw std::runtime_error("L_infty dIDG interval prefix cache entry overflow");
    }

    entry.size = static_cast<u8>(scratch.size());
    for (u32 i = 0; i < entry.size; ++i) {
        entry.prefixes[i] = scratch[i];
    }
}

u64 lpPrefixBound(const block &prefix, u32 sigma)
{
    const u64 shift = prefix.mData[0];
    const u64 base_val = prefix.mData[1] << shift;
    if (sigma == 0) {
        const u64 mask = (shift >= 64) ? 0xFFFFFFFFFFFFFFFFULL : ((1ULL << shift) - 1);
        return base_val | mask;
    }
    return base_val;
}

u64 lpDistancePower(u32 p_norm, u32 h, u64 dist)
{
    if (h > p_norm) {
        return 0;
    }
    if (h == 1) {
        return dist;
    }
    if (h == 2) {
        return dist * dist;
    }

    u64 dist_pow = 1;
    for (u32 exp = 0; exp < h; ++exp) {
        dist_pow *= dist;
    }
    return dist_pow;
}

void fillLpIntervalPrefixCacheEntry(u64 w_item,
                                    u32 delta,
                                    u32 sigma,
                                    bool use_sparse_prefix,
                                    std::vector<block> &scratch,
                                    LpIntervalPrefixCacheEntry &entry)
{
    scratch.clear();
    if (sigma == 0) {
        const u64 start = (w_item > delta) ? (w_item - delta) : 0;
        const u64 end = w_item;
        if (use_sparse_prefix) {
            prefix_trie_sparse_lp_coordinate(start, end, delta, scratch);
        } else {
            prefix_trie(start, end, scratch);
        }
    } else {
        const u64 start = w_item + 1;
        const u64 end = w_item + delta;
        if (use_sparse_prefix) {
            prefix_trie_sparse_lp_coordinate(start, end, delta, scratch);
        } else {
            prefix_trie(start, end, scratch);
        }
    }

    if (scratch.size() > entry.prefixes.size()) {
        throw std::runtime_error("Lp dIDG interval prefix cache entry overflow");
    }

    entry.size = static_cast<u8>(scratch.size());
    for (u32 i = 0; i < entry.size; ++i) {
        entry.prefixes[i] = scratch[i];
        const u64 bound_val = lpPrefixBound(scratch[i], sigma);
        entry.distances[i] = (w_item > bound_val) ? (w_item - bound_val) : (bound_val - w_item);
    }
}

} // namespace

void setDIDGMode(DIdgMode mode)
{
    g_didg_mode = mode;
}

DIdgMode currentDIDGMode()
{
    return g_didg_mode;
}

const char *dIDGModeName(DIdgMode mode)
{
    switch (mode) {
    case DIdgMode::Legacy:
        return "legacy";
    case DIdgMode::LocalMap:
        return "localmap";
    }
    return "unknown";
}

u32 dIDGNumBins(u32 numElements_m)
{
    return oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3).numBins();
}

std::vector<block> sender_dIDG_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_m * dimension  == input_set.size());

    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = use_sparse_prefix ? prefix_sparse_size(delta) : (std::floor(std::log2(2 * delta + 1)) + 1);

    std::vector<block> id_Q;
    buildDIDGIdsSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }
    }

    // Build the OPPRF query keys directly in slot order.  This avoids a
    // vector-of-vector staging table and the second pass that copied it.
    const block padded_slot = block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF);
    const u32 total_r_size = numBins * dimension * prefixes_size;
    std::vector<block> total_r(total_r_size, padded_slot);
    std::vector<block> opprf_input;
    opprf_input.reserve(total_r_size);

    DIdgKeyBuilder key_builder;
    std::vector<block> prefixes;
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];
        if ( index != separate_empty_bin_tip )
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];
            key_builder.resetBase(real_id_Q, alpha);
            for (u64 k = 0; k < dimension; k++)
            {
                u64 Q_item = input_set[index * dimension + k];

                if (use_sparse_prefix) {
                    prefix_path_sparse(Q_item, delta, prefixes);
                } else {
                    prefix_path(Q_item, delta, prefixes);
                }

                key_builder.setDimension(k);
                const u64 slot_base = (static_cast<u64>(i) * dimension + k) * prefixes_size;
                for (u32 p = 0; p < prefixes.size(); p++)
                {
                    opprf_input.push_back(key_builder.hashLiPrefix(prefixes[p]));
                    total_r[slot_base + p] = oc::ZeroBlock;
                }
		        }
		    }
	    }

    std::vector<block> opprf_output(opprf_input.size());

    opprfRecv(opprf_input, chl, opprf_output);

    u32 count_r = 0;
    for (u32 i = 0; i < total_r_size; ++i)
    {
        if (total_r[i] != padded_slot)
        {
            total_r[i] = opprf_output[count_r];
            count_r += 1;
        }else{
            total_r[i] = prng.get<block>();
        }

    }

    // check opprf_output
    assert(count_r == opprf_input.size());

    return total_r;



}

std::vector<block> receiver_dIDG_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num, bool fill_simple_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<block> id_W;
    buildDIDGIdsReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b;
                simple_item_index[i][p] = w_index;
            }
        }
    }

        //for opprf
    //get r_u_k for Receiver (as opprf's Sender)
    // opprf's value
    PRNG prng(sysRandomSeed());
    u32 total_r_size = numBins * dimension;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());


    u64 max_prefixes_per_item = use_sparse_prefix
        ? prefix_sparse_num_bound(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta + 1)) * 2 + 50);

    const auto &W_set = input_set;
    std::vector<LiIntervalPrefixCacheEntry> interval_prefix_cache(
        static_cast<u64>(numElements_n) * dimension);
    std::vector<block> prefix_scratch;
    prefix_scratch.reserve(max_prefixes_per_item);
    for (u64 item = 0; item < numElements_n; ++item) {
        for (u32 k = 0; k < dimension; ++k) {
            auto &entry = interval_prefix_cache[item * dimension + k];
            fillLiIntervalPrefixCacheEntry(W_set[item * dimension + k],
                                           delta,
                                           use_sparse_prefix,
                                           prefix_scratch,
                                           entry);
        }
    }

    u64 opprf_reserve_size = 0;
    for (u64 i = 0; i < numBins; ++i) {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        for (u32 p = 0; p < size; ++p) {
            const u64 id_W_index = bin[p].idx();
            for (u32 k = 0; k < dimension; ++k) {
                opprf_reserve_size += interval_prefix_cache[id_W_index * dimension + k].size;
            }
        }
    }

    KeyValueTable opprf_table;
    opprf_table.reserve(opprf_reserve_size);
    DIdgKeyBuilder key_builder;
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];
            key_builder.resetBase(id_val, alpha);

            for (u64 k = 0; k < dimension; k++)
            {
                const auto &prefix_entry = interval_prefix_cache[id_W_index * dimension + k];
                u32 prefix_size = prefix_entry.size;
                block r_val = total_r[i * dimension + k];
                key_builder.setDimension(k);

                for (u32 t = 0; t < prefix_size; ++t)
                {
                    block final_key = key_builder.hashLiPrefix(prefix_entry.prefixes[t]);
                    insertStrict(opprf_table, final_key, r_val);
                }
            }

        }

    }
    std::vector<block> opprf_keys;
    std::vector<block> opprf_values;
    exportKeyValueTable(opprf_table, opprf_keys, opprf_values);

    opprfSend(opprf_keys, opprf_values, chl);


    return total_r;

}




std::vector<block> sender_dIDG_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_m * dimension  == input_set.size());

    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = use_sparse_prefix ? prefix_sparse_size(delta) : (std::floor(std::log2(2 * delta + 1)) + 1);

    std::vector<block> id_Q;
    buildDIDGIdsSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }
    }

    const block padded_slot = block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF);
    const u32 total_r_size = numBins * dimension * prefixes_size;

    std::vector<block> sender_slot_keys(total_r_size);
    std::vector<block> okvs_input;
    okvs_input.reserve(total_r_size);
    std::vector<block> total_r(total_r_size, padded_slot);

    DIdgKeyBuilder key_builder;
    std::vector<block> prefixes;
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];
        if ( index != separate_empty_bin_tip )
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];
            key_builder.resetBase(real_id_Q, alpha);
            for (u64 k = 0; k < dimension; k++)
            {
                const u64 slot_base = (static_cast<u64>(i) * dimension + k) * prefixes_size;
                u64 Q_item = input_set[index * dimension + k];

                if (use_sparse_prefix) {
                    prefix_path_sparse(Q_item, delta, prefixes);
                } else {
                    prefix_path(Q_item, delta, prefixes);
                }

                key_builder.setDimension(k);
                for (u32 p = 0; p < prefixes.size(); p++)
                {
                    block hash_key = key_builder.hashLiPrefix(prefixes[p]);
                    sender_slot_keys[slot_base + p] = hash_key;
                    okvs_input.push_back(hash_key);
                    total_r[slot_base + p] = oc::ZeroBlock;
                }

                for (u32 p = prefixes.size(); p < prefixes_size; ++p) {
                    const u64 slot = slot_base + p;
                    sender_slot_keys[slot] = simulate_soprf::dummyKey(slot, i * dimension + k);
                }
            }
        } else {
            for (u64 k = 0; k < dimension; ++k) {
                const u64 slot_base = (static_cast<u64>(i) * dimension + k) * prefixes_size;
                for (u32 p = 0; p < prefixes_size; ++p) {
                    const u64 slot = slot_base + p;
                    sender_slot_keys[slot] = simulate_soprf::dummyKey(slot, i * dimension + k);
                }
            }
        }
    }

    //get f_0_jkv, use simulated soprf, sender as soprf's receiver
    std::vector<block> sender_soprf_output;
    simulate_soprf::sendReceiverShares(chl, sender_slot_keys, sender_soprf_output, soprf_stats);


    //get sender okvs input (sender as okvs's receiver)
    std::vector<block> okvs_output(okvs_input.size());

    //start OKVS
    //as okvs recviver
    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size = mPaxos_d.size();

    std::vector<block> okvs_R(okvs_size);
    // coproto::sync_wait(chl.recv(okvs_R));

    //new change, use packed okvs, reduce comm of okvs
    std::vector<uint64_t> packed_data(okvs_size);
    coproto::sync_wait(chl.recv(packed_data));

    u64 bit_width = 64;
    unpack_okvs(packed_data, okvs_R, bit_width);



    mPaxos_d.decode<block>(okvs_input, okvs_output, okvs_R, 1);

    u32 count_r = 0;
    for (u64 i = 0; i < total_r_size; i++)
    {
        if (total_r[i] != padded_slot)
        {
            // total_r[i] = okvs_output[count_r] - sender_soprf_output[i];
            block temp = block(0, okvs_output[count_r].mData[0]);
            block sender_temp = block(0, sender_soprf_output[i].mData[0]);
            total_r[i] = temp - sender_temp;
            count_r++;
        }else{
            total_r[i] = prng.get<block>();
        }

    }

    // check okvs_output
    assert(count_r == okvs_input.size());


    //return okvs decode value - f_0_j,k,v
    return total_r;
}

std::vector<block> receiver_dIDG_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num, bool fill_simple_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<block> id_W;
    buildDIDGIdsReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b;
                simple_item_index[i][p] = w_index;
            }
        }
    }

    PRNG prng(sysRandomSeed());

    u64 max_prefixes_per_item = use_sparse_prefix
        ? prefix_sparse_num_bound(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta + 1)) * 2 + 50);

    const auto &W_set = input_set;
    std::vector<LiIntervalPrefixCacheEntry> interval_prefix_cache(
        static_cast<u64>(numElements_n) * dimension);
    std::vector<block> prefix_scratch;
    prefix_scratch.reserve(max_prefixes_per_item);
    for (u64 item = 0; item < numElements_n; ++item) {
        for (u32 k = 0; k < dimension; ++k) {
            auto &entry = interval_prefix_cache[item * dimension + k];
            fillLiIntervalPrefixCacheEntry(W_set[item * dimension + k],
                                           delta,
                                           use_sparse_prefix,
                                           prefix_scratch,
                                           entry);
        }
    }

    u64 soprf_reserve_size = 0;
    for (u64 i = 0; i < numBins; ++i) {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        for (u32 p = 0; p < size; ++p) {
            const u64 id_W_index = bin[p].idx();
            for (u32 k = 0; k < dimension; ++k) {
                soprf_reserve_size += interval_prefix_cache[id_W_index * dimension + k].size;
            }
        }
    }

    KeyValueTable soprf_table;
    soprf_table.reserve(soprf_reserve_size);
    DIdgKeyBuilder key_builder;
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];
            key_builder.resetBase(id_val, alpha);

            for (u64 k = 0; k < dimension; k++)
            {
                const auto &prefix_entry = interval_prefix_cache[id_W_index * dimension + k];
                u32 prefix_size = prefix_entry.size;
                key_builder.setDimension(k);

                for (u32 t = 0; t < prefix_size; ++t)
                {
                    block final_key = key_builder.hashLiPrefix(prefix_entry.prefixes[t]);
                    insertStrict(soprf_table, final_key, simulate_soprf::value(final_key, 1));
                }
            }

        }

    }
    std::vector<block> soprf_keys;
    std::vector<block> soprf_values;
    exportKeyValueTable(soprf_table, soprf_keys, soprf_values);

    u32 prefixes_size = use_sparse_prefix ? prefix_sparse_size(delta) : (std::floor(std::log2(2 * delta + 1)) + 1);
    u64 total_r_size = static_cast<u64>(numBins) * dimension * prefixes_size;
    //get f_1_j,k,v
    std::vector<block> receiver_soprf_output = simulate_soprf::receiveReceiverShares(chl, total_r_size, soprf_stats);

    for (u64 i = 0; i < receiver_soprf_output.size(); i++)
    {
        block temp = block(0, receiver_soprf_output[i].mData[0]);
        receiver_soprf_output[i] = temp;
    }



    //start OKVS
    //as OKVS sender
    u64 receiver_key_size = soprf_keys.size();
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size = mPaxos_e.size();
    std::vector<block> okvs_R(okvs_size);
    mPaxos_e.solve<block>(soprf_keys, soprf_values, okvs_R, nullptr, 1);

    coproto::sync_wait(chl.send(receiver_key_size));

    // coproto::sync_wait(chl.send(okvs_R));
    u64 bit_width = 64;
    std::vector<u64> packed_data = pack_okvs(okvs_R, bit_width);
    coproto::sync_wait(chl.send(packed_data));



    //return f_1_j,k,v
    return receiver_soprf_output;



}


std::vector<block> sender_dIDG_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_m * dimension  == input_set.size());

    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size_lp_coordinate(delta)
        : static_cast<u32>(std::floor(std::log2(delta + 1)) + 1);

    std::vector<block> id_Q;
    buildDIDGIdsSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }
    }

    u32 num_components = p_norm + 1;
    u64 total_r_size = static_cast<u64>(numBins) * 2 * dimension * prefixes_size * num_components;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());

    std::vector<block> opprf_input;
    std::vector<u64> opprf_output_slots;
    opprf_input.reserve(total_r_size);
    opprf_output_slots.reserve(total_r_size);

    const auto &Q_set = input_set;
    DIdgKeyBuilder key_builder;
    std::vector<block> component_states(num_components);
    std::vector<block> prefixes;
    prefixes.reserve(prefixes_size);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];

        if (index != separate_empty_bin_tip)
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];
            key_builder.resetBase(real_id_Q, alpha);

            for (u64 k = 0; k < dimension; k++)
            {
                key_builder.setDimension(k);
                u64 Q_item = Q_set[index * dimension + k];
                prefixes.clear();

                if (use_sparse_prefix) {
                    prefix_path_sparse_lp_coordinate(Q_item, delta, prefixes);
                } else {
                    u64 temp_prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;
                    prefix_path_plus(Q_item, temp_prefixes_size, prefixes);
                }

                u32 current_p_size = prefixes.size();

                for (u32 sigma = 0; sigma < 2; sigma++)
                {
                    u64 vec_idx = i * (2 * dimension) + sigma * dimension + k;

                    for (u32 h = 1; h <= num_components; ++h) {
                        component_states[h - 1] = key_builder.lpComponentState(sigma, h);
                    }

                    for (u32 p = 0; p < current_p_size; p++)
                    {
                        //p = 1 to p+1
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            block hash_key = key_builder.hashLpPrefix(component_states[h - 1], prefixes[p]);

                            u64 slot = vec_idx * prefixes_size * num_components +
                                       static_cast<u64>(p) * num_components + (h - 1);
                            opprf_input.push_back(hash_key);
                            opprf_output_slots.push_back(slot);
                        }
                    }
                }
            }
        }
    }
    std::vector<block> opprf_output(opprf_input.size());

    opprfRecv(opprf_input, chl, opprf_output);

    assert(opprf_output.size() == opprf_output_slots.size());
    for (u64 i = 0; i < opprf_output.size(); ++i) {
        total_r[opprf_output_slots[i]] = opprf_output[i];
    }

    return total_r;




}

std::vector<block> receiver_dIDG_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num, bool fill_simple_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<block> id_W;
    buildDIDGIdsReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b;
                simple_item_index[i][p] = w_index;
            }
        }
    }

    // for opprf
    // get r_u_k_p for Receiver (as opprf's Sender)
    // opprf's value = random part + compute part
    // get opprf's random value part
    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1;
    u32 total_r_size = numBins * dimension * num_components;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());


    u64 max_prefixes_per_item = use_sparse_prefix
        ? prefix_sparse_num_bound_lp_coordinate(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta / 2 + 1)) * 2 + 50);

    const auto &W_set = input_set;
    DIdgKeyBuilder key_builder;
    std::vector<block> component_states(num_components);
    std::vector<LpIntervalPrefixCacheEntry> interval_prefix_cache(
        static_cast<u64>(numElements_n) * dimension * 2);
    std::vector<block> prefix_scratch;
    prefix_scratch.reserve(max_prefixes_per_item);
    for (u64 item = 0; item < numElements_n; ++item) {
        for (u32 k = 0; k < dimension; ++k) {
            const u64 w_item = W_set[item * dimension + k];
            for (u32 sigma = 0; sigma < 2; ++sigma) {
                auto &entry = interval_prefix_cache[(item * dimension + k) * 2 + sigma];
                fillLpIntervalPrefixCacheEntry(w_item, delta, sigma, use_sparse_prefix, prefix_scratch, entry);
            }
        }
    }

    u64 opprf_reserve_size = 0;
    for (u64 i = 0; i < numBins; ++i) {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        for (u32 p = 0; p < size; ++p) {
            const u64 id_W_index = bin[p].idx();
            for (u32 sigma = 0; sigma < 2; ++sigma) {
                for (u32 k = 0; k < dimension; ++k) {
                    const auto &entry = interval_prefix_cache[(id_W_index * dimension + k) * 2 + sigma];
                    opprf_reserve_size += static_cast<u64>(entry.size) * num_components;
                }
            }
        }
    }

    std::vector<block> opprf_keys;
    std::vector<block> opprf_values;
    opprf_keys.reserve(opprf_reserve_size);
    opprf_values.reserve(opprf_reserve_size);

    // number of all prefixes
    u64 opprf_real_key_size = 0;
    // --- Main Loop ---
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];
            key_builder.resetBase(id_val, alpha);

            for (u32 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    const auto &prefix_entry = interval_prefix_cache[(id_W_index * dimension + k) * 2 + sigma];
                    u32 prefix_size = prefix_entry.size;

                    u64 r_base_idx = i * dimension * num_components + k * num_components;
                    key_builder.setDimension(k);
                    for (u32 h = 1; h <= num_components; ++h) {
                        component_states[h - 1] = key_builder.lpComponentState(sigma, h);
                    }
                    for (u32 t = 0; t < prefix_size; ++t)
                    {
                        block prefix_blk = prefix_entry.prefixes[t];
                        const u64 dist = prefix_entry.distances[t];

                        // Components h (1..p+1)
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            block r_rnd = total_r[r_base_idx + (h - 1)];
                            block final_val;

                            // get opprf Value
                            if (h <= p_norm) {
                                // Value = r + |w - Bound|^h
                                final_val = r_rnd + block(0, lpDistancePower(p_norm, h, dist));
                            } else {
                                // Value = r
                                final_val = r_rnd;
                            }

                            block final_key = key_builder.hashLpPrefix(component_states[h - 1], prefix_blk);

                            opprf_keys.push_back(final_key);
                            opprf_values.push_back(final_val);

                            opprf_real_key_size++;
                        }
                    }
                }
            }
        }
    }
    if (opprf_keys.size() != opprf_reserve_size || opprf_values.size() != opprf_reserve_size) {
        throw std::runtime_error("separate Lp OPPRF key reserve count mismatch");
    }

    deduplicateKeyValuePairs(opprf_keys, opprf_values);

    opprf_real_key_size = opprf_keys.size();

    opprfSend(opprf_keys, opprf_values, chl);


    return total_r;

}


std::vector<block> sender_dIDG_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_m * dimension  == input_set.size());

    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size_lp_coordinate(delta)
        : static_cast<u32>(std::floor(std::log2(delta + 1)) + 1);

    std::vector<block> id_Q;
    buildDIDGIdsSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }
    }

    u32 num_components = p_norm + 1;
    u64 total_r_size = static_cast<u64>(numBins) * 2 * dimension * prefixes_size * num_components;
    std::vector<block> sender_slot_keys(total_r_size);
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());

    std::vector<block> okvs_input;
    std::vector<u64> okvs_slots;
    okvs_input.reserve(total_r_size);
    okvs_slots.reserve(total_r_size);

    const auto &Q_set = input_set;
    DIdgKeyBuilder key_builder;
    std::vector<block> component_states(num_components);
    std::vector<block> prefixes;
    prefixes.reserve(prefixes_size);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];

        if (index != separate_empty_bin_tip)
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];
            key_builder.resetBase(real_id_Q, alpha);

            for (u64 k = 0; k < dimension; k++)
            {
                key_builder.setDimension(k);
                u64 Q_item = Q_set[index * dimension + k];
                prefixes.clear();

                if (use_sparse_prefix) {
                    prefix_path_sparse_lp_coordinate(Q_item, delta, prefixes);
                } else {
                    u64 temp_prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;
                    prefix_path_plus(Q_item, temp_prefixes_size, prefixes);
                }

                u32 current_p_size = prefixes.size();

                for (u32 sigma = 0; sigma < 2; sigma++)
                {
                    u64 vec_idx = i * (2 * dimension) + sigma * dimension + k;

                    for (u32 h = 1; h <= num_components; ++h) {
                        component_states[h - 1] = key_builder.lpComponentState(sigma, h);
                    }

                    for (u32 p = 0; p < current_p_size; p++)
                    {
                        //p = 1 to p+1
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            block hash_key = key_builder.hashLpPrefix(component_states[h - 1], prefixes[p]);

                            u64 slot = vec_idx * prefixes_size * num_components +
                                       static_cast<u64>(p) * num_components + (h - 1);
                            sender_slot_keys[slot] = hash_key;
                            okvs_input.push_back(hash_key);
                            okvs_slots.push_back(slot);
                        }
                    }

                    for (u32 p = current_p_size; p < prefixes_size; ++p)
                    {
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            u64 slot = vec_idx * prefixes_size * num_components +
                                       static_cast<u64>(p) * num_components + (h - 1);
                            sender_slot_keys[slot] = simulate_soprf::dummyKey(slot, i);
                        }
                    }
                }
            }
        }
        else
        {
            for (u64 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; ++k)
                {
                    u64 vec_idx = i * (2 * dimension) + sigma * dimension + k;
                    for (u32 p = 0; p < prefixes_size; ++p)
                    {
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            u64 slot = vec_idx * prefixes_size * num_components +
                                       static_cast<u64>(p) * num_components + (h - 1);
                            sender_slot_keys[slot] = simulate_soprf::dummyKey(slot, i);
                        }
                    }
                }
            }
        }
    }

    //as soprf's receiver
    //get f_0_j_alpha_k_v_h, h \in {1, 2 ... p_norm + 1}
    std::vector<block> sender_soprf_output;
    simulate_soprf::sendReceiverShares(chl, sender_slot_keys, sender_soprf_output, soprf_stats);


    //get sender okvs input (sender as okvs's receiver)
    std::vector<block> okvs_output(okvs_input.size());

    //start OKVS
    //as okvs recviver
    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size = mPaxos_d.size();

    std::vector<block> okvs_R(okvs_size);
    // coproto::sync_wait(chl.recv(okvs_R));

    std::vector<u64> packed_data(okvs_size);
    coproto::sync_wait(chl.recv(packed_data));

    u64 bit_width = 64;
    unpack_okvs(packed_data, okvs_R, bit_width);


    mPaxos_d.decode<block>(okvs_input, okvs_output, okvs_R, 1);

    assert(okvs_output.size() == okvs_slots.size());
    for (u64 i = 0; i < okvs_output.size(); ++i)
    {
        u64 slot = okvs_slots[i];
        block temp = block(0, okvs_output[i].mData[0]);
        block sender_temp = block(0, sender_soprf_output[slot].mData[0]);
        total_r[slot] = temp - sender_temp;
    }

    return total_r;
}

std::vector<block> receiver_dIDG_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num, bool fill_simple_item_index, bool use_sparse_prefix, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<block> id_W;
    buildDIDGIdsReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num, soprf_stats, ecss_stats, use_sparse_prefix);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b;
                simple_item_index[i][p] = w_index;
            }
        }
    }

    PRNG prng(sysRandomSeed());

    u64 num_components = p_norm + 1;
    u64 max_prefixes_per_item = use_sparse_prefix
        ? prefix_sparse_num_bound_lp_coordinate(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta / 2 + 1)) * 2 + 50);

    // number of all prefixes
    u64 soprf_real_key_size = 0;

    const auto &W_set = input_set;
    DIdgKeyBuilder key_builder;
    std::vector<block> component_states(num_components);
    std::vector<LpIntervalPrefixCacheEntry> interval_prefix_cache(
        static_cast<u64>(numElements_n) * dimension * 2);
    std::vector<block> prefix_scratch;
    prefix_scratch.reserve(max_prefixes_per_item);
    for (u64 item = 0; item < numElements_n; ++item) {
        for (u32 k = 0; k < dimension; ++k) {
            const u64 w_item = W_set[item * dimension + k];
            for (u32 sigma = 0; sigma < 2; ++sigma) {
                auto &entry = interval_prefix_cache[(item * dimension + k) * 2 + sigma];
                fillLpIntervalPrefixCacheEntry(w_item, delta, sigma, use_sparse_prefix, prefix_scratch, entry);
            }
        }
    }

    u64 soprf_reserve_size = 0;
    for (u64 i = 0; i < numBins; ++i) {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        for (u32 p = 0; p < size; ++p) {
            const u64 id_W_index = bin[p].idx();
            for (u32 sigma = 0; sigma < 2; ++sigma) {
                for (u32 k = 0; k < dimension; ++k) {
                    const auto &entry = interval_prefix_cache[(id_W_index * dimension + k) * 2 + sigma];
                    soprf_reserve_size += static_cast<u64>(entry.size) * num_components;
                }
            }
        }
    }

    std::vector<block> soprf_keys;
    std::vector<block> soprf_values;
    soprf_keys.reserve(soprf_reserve_size);
    soprf_values.reserve(soprf_reserve_size);
    // --- Main Loop ---
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];
            key_builder.resetBase(id_val, alpha);

            for (u32 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    const auto &prefix_entry = interval_prefix_cache[(id_W_index * dimension + k) * 2 + sigma];
                    u32 prefix_size = prefix_entry.size;

                    // u64 r_base_idx = i * dimension * num_components + k * num_components;
                    key_builder.setDimension(k);
                    for (u32 h = 1; h <= num_components; ++h) {
                        component_states[h - 1] = key_builder.lpComponentState(sigma, h);
                    }
                    for (u32 t = 0; t < prefix_size; ++t)
                    {
                        block prefix_blk = prefix_entry.prefixes[t];
                        const u64 dist = prefix_entry.distances[t];

                        // Components h (1..p+1)
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            block final_val;

                            // get soprf Value
                            if (h <= p_norm) {
                                // Value =  |w - Bound|^h
                                final_val = block(0, lpDistancePower(p_norm, h, dist));
                            } else {
                                // Value = 0
                                final_val = block(0, 0);
                            }

                            block final_key = key_builder.hashLpPrefix(component_states[h - 1], prefix_blk);

                            soprf_keys.push_back(final_key);
                            soprf_values.push_back(final_val + simulate_soprf::value(final_key, 1));

                            soprf_real_key_size++;
                        }
                    }
                }
            }
        }
    }
    if (soprf_keys.size() != soprf_reserve_size || soprf_values.size() != soprf_reserve_size) {
        throw std::runtime_error("separate Lp sOPRF key reserve count mismatch");
    }


    deduplicateKeyValuePairs(soprf_keys, soprf_values);

    soprf_real_key_size = soprf_keys.size();


    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size_lp_coordinate(delta)
        : static_cast<u32>(std::floor(std::log2(2 * delta / 2 + 1)) + 1);
    u64 total_r_size = static_cast<u64>(numBins) * 2 * dimension * prefixes_size * num_components;
    //get f_1_j,sigam,k,v,h
    std::vector<block> receiver_soprf_output = simulate_soprf::receiveReceiverShares(chl, total_r_size, soprf_stats);

    for (u64 i = 0; i < receiver_soprf_output.size(); i++)
    {
        block temp = block(0, receiver_soprf_output[i].mData[0]);
        receiver_soprf_output[i] = temp;
    }

    //start OKVS
    //as OKVS sender
    u64 receiver_key_size = soprf_real_key_size;
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size = mPaxos_e.size();
    std::vector<block> okvs_R(okvs_size);
    mPaxos_e.solve<block>(soprf_keys, soprf_values, okvs_R, nullptr, 1);

    coproto::sync_wait(chl.send(receiver_key_size));
    // coproto::sync_wait(chl.send(okvs_R));
    u64 bit_width = 64;
    std::vector<u64> packed_data = pack_okvs(okvs_R, bit_width);
    coproto::sync_wait(chl.send(packed_data));

    return receiver_soprf_output;

}
