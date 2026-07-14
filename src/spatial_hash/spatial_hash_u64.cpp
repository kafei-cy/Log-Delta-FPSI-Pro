#include "apart/l_infty_protocol_profile.h"
#include "apart/l_p_protocol_profile.h"
#include "spatial_hash/spatial_hash_u64.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>

#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>

using namespace oc;
namespace li_profile = log_delta::apart_l_infty::profile;
namespace lp_profile = log_delta::apart_l_p::profile;

u64 empty_bin_tip = 0xFFFFFFFFFFFFFFFF;

namespace {

constexpr size_t kMaxCachedPrefixes = 64;

block keyDomainLi()
{
    return block(0x4c494b45594c4930ULL, 0x6c6f6764656c7461ULL);
}

block keyDomainLp()
{
    return block(0x4c504b45594c5030ULL, 0x6c6f6764656c7461ULL);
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

class OpprfKeyBuilder {
public:
    void resetBase(const block &bin_value, u32 alpha)
    {
        alpha_ = alpha;
        li_base_state_ = oc::mAesFixedKey.hashBlock(keyDomainLi() ^ bin_value);
        lp_base_state_ = oc::mAesFixedKey.hashBlock(keyDomainLp() ^ bin_value);
    }

    void setDimension(u64 dimension_index)
    {
        dimension_index_ = dimension_index;
        block dimension_alpha = block(dimension_index_, alpha_);
        li_dimension_state_ = oc::mAesFixedKey.hashBlock(li_base_state_ ^ dimension_alpha);
        lp_dimension_state_ = oc::mAesFixedKey.hashBlock(lp_base_state_ ^ dimension_alpha);
    }

    block hashPrefix(const block &prefix)
    {
        return oc::mAesFixedKey.hashBlock(li_dimension_state_ ^ prefix);
    }

    block lpComponentState(u32 sigma, u32 component)
    {
        return oc::mAesFixedKey.hashBlock(lp_dimension_state_ ^ block(sigma, component));
    }

    block hashLpPrefix(const block &component_state, const block &prefix)
    {
        return oc::mAesFixedKey.hashBlock(component_state ^ prefix);
    }

private:
    u32 alpha_ = 0;
    u64 dimension_index_ = 0;
    block li_base_state_ = ZeroBlock;
    block lp_base_state_ = ZeroBlock;
    block li_dimension_state_ = ZeroBlock;
    block lp_dimension_state_ = ZeroBlock;
};

struct PrefixCacheEntry {
    std::array<block, kMaxCachedPrefixes> prefixes;
    u8 size = 0;
};

struct LpIntervalPrefixCacheEntry {
    std::array<block, kMaxCachedPrefixes> prefixes;
    std::array<u64, kMaxCachedPrefixes> distances;
    u8 size = 0;
};

using BlockValueMap = absl::flat_hash_map<block, block, BlockHash, BlockEqual>;
using BlockSet = absl::flat_hash_set<block, BlockHash, BlockEqual>;

void insertUniqueKeyValue(BlockValueMap &table, const block &key, const block &value)
{
    auto [it, inserted] = table.emplace(key, value);
    if (!inserted && !sameBlock(it->second, value)) {
        throw std::runtime_error("duplicate key has different values");
    }
}

void exportKeyValueTable(BlockValueMap &table, std::vector<block> &keys, std::vector<block> &values)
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

void fillPrefixCacheEntry(u64 start,
                          u64 end,
                          u32 delta,
                          bool use_sparse_prefix,
                          std::vector<block> &scratch,
                          PrefixCacheEntry &entry)
{
    scratch.clear();
    if (use_sparse_prefix)
    {
        prefix_trie_sparse(start, end, delta, scratch);
    }
    else
    {
        prefix_trie(start, end, scratch);
    }

    if (scratch.size() > entry.prefixes.size()) {
        throw std::runtime_error("prefix cache entry overflow");
    }

    entry.size = static_cast<u8>(scratch.size());
    std::copy(scratch.begin(), scratch.end(), entry.prefixes.begin());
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
        throw std::runtime_error("Lp interval prefix cache entry overflow");
    }

    entry.size = static_cast<u8>(scratch.size());
    for (u32 i = 0; i < entry.size; ++i) {
        entry.prefixes[i] = scratch[i];
        const u64 bound_val = lpPrefixBound(scratch[i], sigma);
        entry.distances[i] = (w_item > bound_val) ? (w_item - bound_val) : (bound_val - w_item);
    }
}

void deduplicateKeyValuePairs(std::vector<block> &keys, std::vector<block> &values)
{
    assert(keys.size() == values.size());

    BlockValueMap table;
    table.reserve(keys.size());

    for (size_t i = 0; i < keys.size(); ++i) {
        insertUniqueKeyValue(table, keys[i], values[i]);
    }

    exportKeyValueTable(table, keys, values);
}

void deduplicateKeyValuePairsKeepFirst(std::vector<block> &keys, std::vector<block> &values)
{
    assert(keys.size() == values.size());

    BlockSet seen;
    seen.reserve(keys.size());

    size_t write = 0;
    for (size_t read = 0; read < keys.size(); ++read) {
        auto [_, inserted] = seen.insert(keys[read]);
        if (inserted) {
            keys[write] = keys[read];
            values[write] = values[read];
            ++write;
        }
    }

    keys.resize(write);
    values.resize(write);
}

void deduplicateKeysInPlace(std::vector<block> &keys)
{
    BlockSet seen;
    seen.reserve(keys.size());

    size_t write = 0;
    for (size_t read = 0; read < keys.size(); ++read) {
        auto [_, inserted] = seen.insert(keys[read]);
        if (inserted) {
            keys[write++] = keys[read];
        }
    }
    keys.resize(write);
}

} // namespace

//we add hash(ceil) in the end, as input for CuckooHash
void ceil_vec(std::vector<u64> &input_set, std::vector<block> &output_set, u64 delta, u64 dimension){

    u64 divisor = 2 * delta;
    u64 out_size = input_set.size() / dimension;
    output_set.resize(out_size);
    std::vector<uint8_t> ceil_bytes_vec(dimension * sizeof(u64));
    for (size_t i = 0; i < out_size; ++i)
    {

        for (size_t j = 0; j < dimension; j++)
        {
            // u64 temp_i_j = std::floor(input_set[i * dimension + j] / divisor);
            u64 temp_i_j = input_set[i * dimension + j] / divisor;
            memcpy(ceil_bytes_vec.data() + j * sizeof(u64), &temp_i_j , sizeof(u64));
        }
        output_set[i] = Hash::BytesToBlock(ceil_bytes_vec.data(), ceil_bytes_vec.size());
    }
    return;
}

//compute 
std::vector<u64> preprocess(const std::vector<u64>& input, u64 dimension, u64 delta) {
    const u64 divisor = 2 * delta;
    std::vector<u64> processed(input.size());
    
    for (size_t i = 0; i < input.size(); ++i) {
        // processed[i] = std::round(input[i] / divisor);
        processed[i] = (input[i] + delta) / divisor;
    }
    
    return processed;
}



//we add hash(neighbor) in the end, as input for SimpleHash
void neighbor(std::vector<u64> &input_set, std::vector<block> &output_set, std::vector<u64> &exband_set, u64 delta, u64 dimension){

    u64 exband_element = 1ULL << dimension;
    u64 element_size = input_set.size() / dimension;

    u64 exband_set_size = element_size * exband_element * dimension;
    exband_set.resize(exband_set_size);

    //Let each coordinate be transformed into a block through a hash function
    u64 out_size = element_size * exband_element;
    output_set.resize(out_size);
    std::vector<uint8_t> neighbor_bytes_vec(dimension * sizeof(u64));
    std::vector<u64> processed_coords(dimension);
    const u64 divisor = 2 * delta;

    for (u64 i = 0; i < element_size; ++i)
    {
        const u64 base_idx = i * dimension;
        for (u64 d = 0; d < dimension; ++d)
        {
            processed_coords[d] = (input_set[base_idx + d] + delta) / divisor;
        }

        for (u64 mask = 0; mask < exband_element; ++mask)
        {
            const u64 out_idx = i * exband_element + mask;
            const u64 set_base = out_idx * dimension;
            for (u64 d = 0; d < dimension; ++d)
            {
                const u64 offset = (mask >> d) & 1;
                const u64 temp_i_j = processed_coords[d] - offset;
                exband_set[set_base + d] = temp_i_j;
                memcpy(neighbor_bytes_vec.data() + d * sizeof(u64), &temp_i_j, sizeof(u64));
            }
            output_set[out_idx] = Hash::BytesToBlock(neighbor_bytes_vec.data(), neighbor_bytes_vec.size());
        }
    }

    
    return;
}


/**
 * @param[cuckoo_item_index]: for every elements in bins, remember it's original number in input set
 * @note create for NewNewFPSI
 */
std::vector<block> sender_spatial_hash_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix){
    li_profile::PhaseTrace trace("sender_spatial_hash_with_opprf", 0);

    assert(numElements_m * dimension  == input_set.size());

    //for spatial hash
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size(delta)
        : static_cast<u32>(std::floor(std::log2(2 * delta + 1)) + 1);


    ceil_vec(input_set, ceil_block_set, delta, dimension);
    trace.mark("ceil_vec");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(ceil_block_set, cuckooSeed);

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
            cuckoo_item_index[i] = empty_bin_tip;
        }                              
    }  
    trace.mark("cuckoo_insert_index");

    //for opprf
    // ceil(Q)||k||prefix||alpha
    // insert into cuckoo hash table is hash(Q_{j,0}||...||Q_{j,dimension - 1})
    u32 total_r_size = numBins * dimension * prefixes_size;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());
    std::vector<block> opprf_input;
    std::vector<u64> opprf_output_slots;
    opprf_input.reserve(total_r_size);
    opprf_output_slots.reserve(total_r_size);

    const auto &Q_set = input_set;
    std::vector<block> prefixes;
    prefixes.reserve(prefixes_size);
    OpprfKeyBuilder key_builder;
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];
        if ( index != empty_bin_tip )
        {
            auto alpha = bin.hashIdx();
            block ceil_Q = ceil_block_set[index];
            key_builder.resetBase(ceil_Q, alpha);
            for (u64 k = 0; k < dimension; k++)
            {
                key_builder.setDimension(k);
                u64 Q_item = Q_set[index * dimension + k];
                if (use_sparse_prefix)
                {
                    prefix_path_sparse(Q_item, delta, prefixes);
                }
                else
                {
                    prefix_path_plus(Q_item, prefixes_size, prefixes);
                }

                for (u32 p = 0; p < prefixes.size(); p++)
                {
                    block hash_key = key_builder.hashPrefix(prefixes[p]);

                    opprf_input.push_back(hash_key);
                    opprf_output_slots.push_back((i * dimension + k) * prefixes_size + p);

                }

            }
        }
    }
    trace.mark("opprf_input_build");

    std::vector<block> opprf_output(opprf_input.size());
    opprfRecv(opprf_input, chl, opprf_output);
    trace.mark("opprf_recv");

    assert(opprf_output.size() == opprf_output_slots.size());
    for (u64 i = 0; i < opprf_output.size(); ++i)
    {
        total_r[opprf_output_slots[i]] = opprf_output[i];
    }
    trace.mark("scatter_output");
    trace.print();

    return total_r;
}

/**
 * @param[simple_item_index]: for every elements in bins, remember it's original number in input set
 * @note create for NewNewFPSI
 */
std::vector<block> receiver_spatial_hash_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, bool use_sparse_prefix, bool fill_simple_item_index){
    li_profile::PhaseTrace trace("receiver_spatial_hash_with_opprf", 1);

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<u64> exband_set;
    std::vector<block> neighbor_block_set;
    u64 exband_element = 1ULL << dimension;

    neighbor(input_set, neighbor_block_set, exband_set, delta, dimension);
    trace.mark("neighbor");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, neighbor_block_set.size(), ssp, 3);
    sIdx.insertItems(neighbor_block_set, cuckooSeed);

    u64 simple_entry_count = 0;
    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        simple_entry_count += size;

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b / exband_element;
                simple_item_index[i][p] = w_index;
            }
        }
    }   
    trace.count("simple_entry_count", simple_entry_count);
    trace.mark("simple_hash_index");

    //for opprf
    //get r_u_k for Receiver (as opprf's Sender)
    // opprf's value
    PRNG prng(sysRandomSeed());
    u32 total_r_size = numBins * dimension;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());

    const auto &W_set = input_set;
    std::vector<PrefixCacheEntry> interval_prefix_cache(static_cast<u64>(numElements_n) * dimension);
    const u64 prefix_reserve = use_sparse_prefix
        ? prefix_sparse_num_bound(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta + 1)) * 2 + 2);
    u64 max_prefixes_observed = 0;
    u64 total_prefixes_observed = 0;
    std::vector<block> prefix_scratch;
    prefix_scratch.reserve(prefix_reserve);
    for (u64 item = 0; item < numElements_n; ++item)
    {
        for (u64 k = 0; k < dimension; ++k)
        {
            u64 w_item = W_set[item * dimension + k];
            u64 start = (w_item > delta) ? (w_item - delta) : 0;
            u64 end = w_item + delta;

            auto &prefixes = interval_prefix_cache[item * dimension + k];
            fillPrefixCacheEntry(start, end, delta, use_sparse_prefix, prefix_scratch, prefixes);
            max_prefixes_observed = std::max<u64>(max_prefixes_observed, prefixes.size);
            total_prefixes_observed += prefixes.size;
        }
    }
    trace.count("max_prefixes", max_prefixes_observed);
    if (numElements_n != 0 && dimension != 0) {
        trace.measure("avg_prefixes", static_cast<double>(total_prefixes_observed) /
                                       static_cast<double>(static_cast<u64>(numElements_n) * dimension));
    }
    trace.mark("interval_prefix_cache");

    const u64 max_possible_size = simple_entry_count * dimension * max_prefixes_observed;
    std::vector<block> opprf_keys;
    std::vector<block> opprf_values;
    opprf_keys.reserve(max_possible_size);
    opprf_values.reserve(max_possible_size);

    u64 raw_opprf_keys = 0;
    OpprfKeyBuilder key_builder;
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto neighbor_set_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block neighbor_val = neighbor_block_set[neighbor_set_index];
            key_builder.resetBase(neighbor_val, alpha);
            u64 index = neighbor_set_index / exband_element;

            for (u64 k = 0; k < dimension; k++)
            {
                key_builder.setDimension(k);
                const auto &current_prefixes = interval_prefix_cache[index * dimension + k];
                block r_val = total_r[i * dimension + k];

                for (u32 t = 0; t < current_prefixes.size; ++t)
                {
                    // Key = Neighbor || k || prefix || alpha
                    block final_key = key_builder.hashPrefix(current_prefixes.prefixes[t]);
                    opprf_keys.push_back(final_key);
                    opprf_values.push_back(r_val);
                    ++raw_opprf_keys;
                }
            }

        }
        
    }
    trace.count("raw_opprf_keys", raw_opprf_keys);
    trace.mark("opprf_kv_build");

    deduplicateKeyValuePairsKeepFirst(opprf_keys, opprf_values);
    trace.count("dedup_opprf_keys", opprf_keys.size());
    trace.mark("deduplicate");

    opprfSend(opprf_keys, opprf_values, chl);
    trace.mark("opprf_send");
    trace.print();


    return total_r;
}



/**
 * @param[cuckoo_item_index]: for every elements in bins, remember it's original number in input set
 * @note create for NewNewFPSI
 */
std::vector<block> sender_spatial_hash_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, simulate_soprf::Stats *soprf_stats, bool use_sparse_prefix){
    li_profile::PhaseTrace trace("sender_spatial_hash_with_soprf", 0);

    assert(numElements_m * dimension  == input_set.size());

    //for spatial hash
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size(delta)
        : static_cast<u32>(std::floor(std::log2(2 * delta + 1)) + 1);


    ceil_vec(input_set, ceil_block_set, delta, dimension);
    trace.mark("ceil_vec");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(ceil_block_set, cuckooSeed);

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
            cuckoo_item_index[i] = empty_bin_tip;
        }                              
    }  
    trace.mark("cuckoo_insert_index");

    // Generate the sender-side sOPRF inputs. The actual PRF share generation is
    // simulated, but the following OKVS query remains part of the protocol.
    u32 total_r_size = numBins * dimension * prefixes_size;
    std::vector<block> sender_slot_keys(total_r_size);
    std::vector<block> okvs_input;
    std::vector<u64> okvs_slots;
    okvs_input.reserve(total_r_size);
    okvs_slots.reserve(total_r_size);

    const auto &Q_set = input_set;
    std::vector<block> prefixes;
    prefixes.reserve(prefixes_size);
    OpprfKeyBuilder key_builder;
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];
        if ( index != empty_bin_tip )
        {
            auto alpha = bin.hashIdx();
            block ceil_Q = ceil_block_set[index];
            key_builder.resetBase(ceil_Q, alpha);
            for (u64 k = 0; k < dimension; k++)
            {
                key_builder.setDimension(k);
                u64 Q_item = Q_set[index * dimension + k];
                prefixes.clear();
                if (use_sparse_prefix)
                {
                    prefix_path_sparse(Q_item, delta, prefixes);
                }
                else
                {
                    prefix_path_plus(Q_item, prefixes_size, prefixes);
                }

                for (u32 p = 0; p < prefixes.size(); p++)
                {
                    block hash_key = key_builder.hashPrefix(prefixes[p]);
                    u64 slot = (i * dimension + k) * prefixes_size + p;
                    sender_slot_keys[slot] = hash_key;
                    okvs_input.push_back(hash_key);
                    okvs_slots.push_back(slot);
                }

                for (u32 p = prefixes.size(); p < prefixes_size; p++)
                {
                    u64 slot = (i * dimension + k) * prefixes_size + p;
                    sender_slot_keys[slot] = simulate_soprf::dummyKey(slot, i);
                }

            }
        }
        else
        {
            for (u64 k = 0; k < dimension; k++)
            {
                for (u32 p = 0; p < prefixes_size; p++)
                {
                    u64 slot = (i * dimension + k) * prefixes_size + p;
                    sender_slot_keys[slot] = simulate_soprf::dummyKey(slot, i);
                }
            }
        }
    }
    trace.count("prefixes_size", prefixes_size);
    trace.count("sim_soprf_slots", sender_slot_keys.size());
    trace.count("sender_okvs_queries", okvs_input.size());
    trace.mark("soprf_key_build");

    std::vector<block> sender_soprf_shares;
    simulate_soprf::sendReceiverShares(chl, sender_slot_keys, sender_soprf_shares, soprf_stats);
    trace.mark("simulate_soprf_send");

    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    trace.count("dedup_soprf_keys", receiver_key_size);

    volePSI::Baxos mPaxos_d;
    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size = mPaxos_d.size();
    trace.count("okvs_size", okvs_size);

    std::vector<block> okvs_R(okvs_size);
    std::vector<u64> packed_data(okvs_size);
    coproto::sync_wait(chl.recv(packed_data));
    trace.mark("okvs_recv");

    u64 bit_width = 64;
    unpack_okvs(packed_data, okvs_R, bit_width);

    std::vector<block> okvs_output(okvs_input.size());
    mPaxos_d.decode<block>(okvs_input, okvs_output, okvs_R, 1);
    trace.mark("okvs_decode");

    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());
    assert(okvs_output.size() == okvs_slots.size());
    for (u64 i = 0; i < okvs_output.size(); ++i)
    {
        u64 slot = okvs_slots[i];
        block decoded = block(0, okvs_output[i].mData[0]);
        block sender_share = block(0, sender_soprf_shares[slot].mData[0]);
        total_r[slot] = decoded - sender_share;
    }
    trace.mark("scatter_output");
    trace.print();

    return total_r;
}

/**
 * @param[simple_item_index]: for every elements in bins, remember it's original number in input set
 * @note create for NewNewFPSI
 */
std::vector<block> receiver_spatial_hash_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, simulate_soprf::Stats *soprf_stats, bool fill_simple_item_index, bool use_sparse_prefix){
    li_profile::PhaseTrace trace("receiver_spatial_hash_with_soprf", 1);

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<u64> exband_set;
    std::vector<block> neighbor_block_set;
    u64 exband_element = 1ULL << dimension;

    neighbor(input_set, neighbor_block_set, exband_set, delta, dimension);
    trace.mark("neighbor");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, neighbor_block_set.size(), ssp, 3);
    sIdx.insertItems(neighbor_block_set, cuckooSeed);

    u64 simple_entry_count = 0;
    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        simple_entry_count += size;

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b / exband_element;
                simple_item_index[i][p] = w_index;
            }
        }
    }   
    trace.count("simple_entry_count", simple_entry_count);
    trace.mark("simple_hash_index");

    const u64 prefix_reserve = use_sparse_prefix
        ? prefix_sparse_num_bound(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta + 1)) * 2 + 50);

    const auto &W_set = input_set;
    std::vector<PrefixCacheEntry> interval_prefix_cache(static_cast<u64>(numElements_n) * dimension);
    std::vector<block> prefix_scratch;
    prefix_scratch.reserve(prefix_reserve);
    u64 max_prefixes_observed = 0;

    for (u64 item = 0; item < numElements_n; ++item)
    {
        for (u64 k = 0; k < dimension; ++k)
        {
            u64 w_item = W_set[item * dimension + k];
            u64 start = (w_item > delta) ? (w_item - delta) : 0;
            u64 end = w_item + delta;
            auto &entry = interval_prefix_cache[item * dimension + k];
            fillPrefixCacheEntry(start, end, delta, use_sparse_prefix, prefix_scratch, entry);
            max_prefixes_observed = std::max<u64>(max_prefixes_observed, entry.size);
        }
    }
    trace.mark("interval_prefix_cache");

    const u64 max_possible_size = simple_entry_count * dimension * max_prefixes_observed;
    std::vector<block> receiver_keys;
    receiver_keys.reserve(max_possible_size);

    OpprfKeyBuilder key_builder;
    u64 raw_soprf_keys = 0;
    u64 total_prefixes_observed = 0;
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto neighbor_set_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block neighbor_val = neighbor_block_set[neighbor_set_index];
            key_builder.resetBase(neighbor_val, alpha);
            u64 index = neighbor_set_index / exband_element;

            for (u64 k = 0; k < dimension; k++)
            {
                key_builder.setDimension(k);
                const auto &current_prefixes = interval_prefix_cache[index * dimension + k];
                u32 prefix_size = current_prefixes.size;
                total_prefixes_observed += prefix_size;

                for (u32 t = 0; t < prefix_size; ++t)
                {
                    // Key = Neighbor || k || prefix || alpha
                    block final_key = key_builder.hashPrefix(current_prefixes.prefixes[t]);
                    receiver_keys.push_back(final_key);
                    ++raw_soprf_keys;
                }
            }

        }
        
    }
    trace.count("raw_soprf_keys", raw_soprf_keys);
    trace.count("max_prefixes", max_prefixes_observed);
    if (simple_entry_count != 0 && dimension != 0) {
        trace.measure("avg_prefixes", static_cast<double>(total_prefixes_observed) /
                                       static_cast<double>(simple_entry_count * dimension));
    }
    trace.mark("soprf_key_build");

    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size(delta)
        : static_cast<u32>(std::floor(std::log2(2 * delta + 1)) + 1);
    u32 total_r_size = numBins * dimension * prefixes_size;
    trace.count("prefixes_size", prefixes_size);
    trace.count("total_r_size", total_r_size);
    trace.count("sim_soprf_slots", total_r_size);
    std::vector<block> receiver_soprf_output = simulate_soprf::receiveReceiverShares(chl, total_r_size, soprf_stats);
    for (u64 i = 0; i < receiver_soprf_output.size(); i++)
    {
        receiver_soprf_output[i] = block(0, receiver_soprf_output[i].mData[0]);
    }
    trace.mark("simulate_soprf_recv");

    deduplicateKeysInPlace(receiver_keys);
    trace.count("dedup_soprf_keys", receiver_keys.size());
    trace.mark("soprf_deduplicate");

    std::vector<block> receiver_values;
    receiver_values.resize(receiver_keys.size());
    for (u64 i = 0; i < receiver_keys.size(); ++i)
    {
        receiver_values[i] = simulate_soprf::value(receiver_keys[i], 1);
    }
    trace.mark("soprf_value_build");

    u64 receiver_key_size = receiver_keys.size();
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size = mPaxos_e.size();
    trace.count("okvs_size", okvs_size);
    std::vector<block> okvs_R(okvs_size);
    mPaxos_e.solve<block>(receiver_keys, receiver_values, okvs_R, nullptr, 1);
    trace.mark("okvs_solve");

    coproto::sync_wait(chl.send(receiver_key_size));
    u64 bit_width = 64;
    std::vector<u64> packed_data = pack_okvs(okvs_R, bit_width);
    coproto::sync_wait(chl.send(packed_data));
    trace.mark("okvs_send");
    trace.print();

    return receiver_soprf_output;
}


std::vector<block> sender_spatial_hash_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix){

    lp_profile::PhaseTrace trace("sender_spatial_hash_opprf_lp", 0);
    trace.count("numElements_m", numElements_m);
    trace.count("dimension", dimension);
    trace.count("delta", delta);
    trace.count("p_norm", p_norm);
    assert(numElements_m * dimension  == input_set.size());

    // for spatial hash
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    // prefix_path's input is delta/2
    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size_lp_coordinate(delta)
        : static_cast<u32>(std::floor(std::log2(delta + 1)) + 1);


    ceil_vec(input_set, ceil_block_set, delta, dimension);
    trace.mark("ceil_vec");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(ceil_block_set, cuckooSeed);
    trace.mark("cuckoo_insert");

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
            cuckoo_item_index[i] = empty_bin_tip;
        }                              
    }  
    trace.count("numBins", numBins);
    trace.count("prefixes_size", prefixes_size);
    trace.mark("cuckoo_index_export");

    u32 num_components = p_norm + 1;
    u64 total_r_size = static_cast<u64>(numBins) * 2 * dimension * prefixes_size * num_components;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());

    std::vector<block> opprf_input;
    std::vector<u64> opprf_output_slots;
    opprf_input.reserve(total_r_size);
    opprf_output_slots.reserve(total_r_size);

    const auto &Q_set = input_set;
    OpprfKeyBuilder key_builder;
    std::vector<block> component_states(num_components);
    std::vector<block> prefixes;
    prefixes.reserve(prefixes_size);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];

        if (index != empty_bin_tip)
        {
            auto alpha = bin.hashIdx();
            block ceil_Q = ceil_block_set[index];
            key_builder.resetBase(ceil_Q, alpha);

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
    trace.count("opprf_queries", opprf_input.size());
    trace.mark("opprf_query_build");

    std::vector<block> opprf_output(opprf_input.size());

    opprfRecv(opprf_input, chl, opprf_output);
    trace.mark("opprf_recv");

    assert(opprf_output.size() == opprf_output_slots.size());
    for (u64 i = 0; i < opprf_output.size(); ++i) {
        total_r[opprf_output_slots[i]] = opprf_output[i];
    }
    trace.mark("opprf_scatter");
    trace.print();

    return total_r;
}

std::vector<block> receiver_spatial_hash_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, bool fill_simple_item_index, bool use_sparse_prefix){

    lp_profile::PhaseTrace trace("receiver_spatial_hash_opprf_lp", 1);
    trace.count("numElements_n", numElements_n);
    trace.count("dimension", dimension);
    trace.count("delta", delta);
    trace.count("p_norm", p_norm);
    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<u64> exband_set;
    std::vector<block> neighbor_block_set;
    u64 exband_element = 1ULL << dimension;

    neighbor(input_set, neighbor_block_set, exband_set, delta, dimension);
    trace.count("neighbor_blocks", neighbor_block_set.size());
    trace.mark("neighbor");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, neighbor_block_set.size(), ssp, 3);
    sIdx.insertItems(neighbor_block_set, cuckooSeed);
    trace.mark("simple_index");

    u64 simple_entry_count = 0;
    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        simple_entry_count += size;

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b / exband_element;
                simple_item_index[i][p] = w_index;
            }
        }
    }   
    trace.count("numBins", numBins);
    trace.count("simple_entry_count", simple_entry_count);
    trace.mark("simple_index_export");

    // for opprf
    // get r_u_k_p for Receiver (as opprf's Sender)
    // opprf's value = random part + compute part
    // get opprf's random value part
    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1; 
    u32 total_r_size = numBins * dimension * num_components;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());


    // Worst Case
    // max_prefixes_size's worst case is around 2 * log2(delta)
    // We need leave enough space
    // sender's prefix_path input is delta/2
    u64 max_prefixes_per_item = use_sparse_prefix
        ? prefix_sparse_num_bound_lp_coordinate(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta / 2 + 1)) * 2 + 50);

    // Key = Neighbor|| sigma || k || prefix || alpha || h
    // number of all prefixes  
    u64 opprf_real_key_size = 0;
 
    const auto &W_set = input_set;
    OpprfKeyBuilder key_builder;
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
    trace.mark("interval_prefix_cache");

    u64 opprf_reserve_size = 0;
    for (u64 i = 0; i < numBins; ++i) {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        for (u32 p = 0; p < size; ++p) {
            const u64 neighbor_set_index = bin[p].idx();
            const u64 index = neighbor_set_index / exband_element;
            for (u32 sigma = 0; sigma < 2; ++sigma) {
                for (u32 k = 0; k < dimension; ++k) {
                    const auto &entry = interval_prefix_cache[(index * dimension + k) * 2 + sigma];
                    opprf_reserve_size += static_cast<u64>(entry.size) * num_components;
                }
            }
        }
    }
    trace.count("opprf_reserve_keys", opprf_reserve_size);
    trace.mark("opprf_reserve_count");

    std::vector<block> opprf_keys;
    std::vector<block> opprf_values;
    opprf_keys.reserve(opprf_reserve_size);
    opprf_values.reserve(opprf_reserve_size);

    // --- Main Loop ---
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto neighbor_set_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block neighbor_val = neighbor_block_set[neighbor_set_index];
            key_builder.resetBase(neighbor_val, alpha);

            for (u32 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    key_builder.setDimension(k);
                    u64 index = neighbor_set_index / exband_element;
                    const auto &prefix_entry = interval_prefix_cache[(index * dimension + k) * 2 + sigma];
                    u32 prefix_size = prefix_entry.size;

                    for (u32 h = 1; h <= num_components; ++h) {
                        component_states[h - 1] = key_builder.lpComponentState(sigma, h);
                    }

                    u64 r_base_idx = i * dimension * num_components + k * num_components;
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

                            // Key = Neighbor || sigma || k || prefix || alpha || h
                            block final_key = key_builder.hashLpPrefix(component_states[h - 1], prefix_blk);

                            opprf_keys.push_back(final_key);
                            opprf_values.push_back(final_val);
                            ++opprf_real_key_size;
                        }
                    }
                }
            }
        }
    }
    trace.count("opprf_raw_keys", opprf_real_key_size);
    if (opprf_keys.size() != opprf_reserve_size || opprf_values.size() != opprf_reserve_size) {
        throw std::runtime_error("Lp OPPRF key reserve count mismatch");
    }
    trace.mark("opprf_kv_build");

    deduplicateKeyValuePairsKeepFirst(opprf_keys, opprf_values);
    trace.count("opprf_dedup_keys", opprf_keys.size());
    trace.mark("opprf_deduplicate");

    opprfSend(opprf_keys, opprf_values, chl);
    trace.mark("opprf_send");
    trace.print();


    return total_r;

}


std::vector<block> sender_spatial_hash_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, simulate_soprf::Stats *soprf_stats, bool use_sparse_prefix){

    lp_profile::PhaseTrace trace("sender_spatial_hash_soprf_lp", 0);
    trace.count("numElements_m", numElements_m);
    trace.count("dimension", dimension);
    trace.count("delta", delta);
    trace.count("p_norm", p_norm);
    assert(numElements_m * dimension  == input_set.size());

    // for spatial hash
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    // prefix_path's input is delta/2
    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size_lp_coordinate(delta)
        : static_cast<u32>(std::floor(std::log2(delta + 1)) + 1);


    ceil_vec(input_set, ceil_block_set, delta, dimension);
    trace.mark("ceil_vec");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(ceil_block_set, cuckooSeed);
    trace.mark("cuckoo_insert");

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
            cuckoo_item_index[i] = empty_bin_tip;
        }                              
    }  
    trace.count("numBins", numBins);
    trace.count("prefixes_size", prefixes_size);
    trace.mark("cuckoo_index_export");

    u32 num_components = p_norm + 1;
    u64 total_r_size = static_cast<u64>(numBins) * 2 * dimension * prefixes_size * num_components;
    std::vector<block> sender_slot_keys(total_r_size);
    std::vector<block> sender_soprf_shares;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());

    std::vector<block> okvs_input;
    std::vector<u64> okvs_slots;
    okvs_input.reserve(total_r_size);
    okvs_slots.reserve(total_r_size);

    const auto &Q_set = input_set;
    OpprfKeyBuilder key_builder;
    std::vector<block> component_states(num_components);
    std::vector<block> prefixes;
    prefixes.reserve(prefixes_size);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];

        if (index != empty_bin_tip)
        {
            auto alpha = bin.hashIdx();
            block ceil_Q = ceil_block_set[index];
            key_builder.resetBase(ceil_Q, alpha);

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
    trace.count("okvs_input_keys", okvs_input.size());
    trace.count("sim_soprf_slots", sender_slot_keys.size());
    trace.mark("soprf_query_build");

    simulate_soprf::sendReceiverShares(chl, sender_slot_keys, sender_soprf_shares, soprf_stats);
    trace.mark("simulate_soprf_send");

    //start OKVS
    //as okvs recviver
    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    trace.count("receiver_key_size", receiver_key_size);
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size = mPaxos_d.size();
    trace.count("okvs_size", okvs_size);
    
    std::vector<block> okvs_R(okvs_size);
    // coproto::sync_wait(chl.recv(okvs_R));

    std::vector<u64> packed_data(okvs_size);
    coproto::sync_wait(chl.recv(packed_data));
    trace.mark("okvs_recv");

    u64 bit_width = 64;
    unpack_okvs(packed_data, okvs_R, bit_width);
    trace.mark("okvs_unpack");

    std::vector<block> okvs_output(okvs_input.size());
    mPaxos_d.decode<block>(okvs_input, okvs_output, okvs_R, 1);
    trace.mark("okvs_decode");

    assert(okvs_output.size() == okvs_slots.size());
    for (u64 i = 0; i < okvs_output.size(); ++i)
    {
        u64 slot = okvs_slots[i];
        block temp = block(0, okvs_output[i].mData[0]);
        block sender_temp = block(0, sender_soprf_shares[slot].mData[0]);
        total_r[slot] = temp - sender_temp;
    }
    trace.mark("okvs_scatter");
    trace.print();



    return total_r;
}

std::vector<block> receiver_spatial_hash_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, simulate_soprf::Stats *soprf_stats, bool fill_simple_item_index, bool use_sparse_prefix){

    lp_profile::PhaseTrace trace("receiver_spatial_hash_soprf_lp", 1);
    trace.count("numElements_n", numElements_n);
    trace.count("dimension", dimension);
    trace.count("delta", delta);
    trace.count("p_norm", p_norm);
    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.clear();
    if (fill_simple_item_index) {
        simple_item_index.resize(numBins);
    }

    std::vector<u64> exband_set;
    std::vector<block> neighbor_block_set;
    u64 exband_element = 1ULL << dimension;

    neighbor(input_set, neighbor_block_set, exband_set, delta, dimension);
    trace.count("neighbor_blocks", neighbor_block_set.size());
    trace.mark("neighbor");

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, neighbor_block_set.size(), ssp, 3);
    sIdx.insertItems(neighbor_block_set, cuckooSeed);
    trace.mark("simple_index");

    u64 simple_entry_count = 0;
    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        simple_entry_count += size;

        if (fill_simple_item_index) {
            simple_item_index[i].resize(size);
            for (u32 p = 0; p < size; ++p)
            {
                auto b = bin[p].idx();
                u64 w_index = b / exband_element;
                simple_item_index[i][p] = w_index;
            }
        }
    }   
    trace.count("numBins", numBins);
    trace.count("simple_entry_count", simple_entry_count);
    trace.mark("simple_index_export");


    // Worst Case
    // max_prefixes_size's worst case is around 2 * log2(delta)
    // We need leave enough space
    // sender's prefix_path input is delta/2
    u64 num_components = p_norm + 1;
    u64 max_prefixes_per_item = use_sparse_prefix
        ? prefix_sparse_num_bound_lp_coordinate(delta)
        : static_cast<u64>(std::floor(std::log2(2 * delta / 2 + 1)) * 2 + 50);

    // Key = Neighbor|| sigma || k || prefix || alpha || h
    // number of all prefixes  
    u64 soprf_real_key_size = 0;
 
    const auto &W_set = input_set;
    OpprfKeyBuilder key_builder;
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
    trace.mark("interval_prefix_cache");

    u64 soprf_reserve_size = 0;
    for (u64 i = 0; i < numBins; ++i) {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];
        for (u32 p = 0; p < size; ++p) {
            const u64 neighbor_set_index = bin[p].idx();
            const u64 index = neighbor_set_index / exband_element;
            for (u32 sigma = 0; sigma < 2; ++sigma) {
                for (u32 k = 0; k < dimension; ++k) {
                    const auto &entry = interval_prefix_cache[(index * dimension + k) * 2 + sigma];
                    soprf_reserve_size += static_cast<u64>(entry.size) * num_components;
                }
            }
        }
    }
    trace.count("soprf_reserve_keys", soprf_reserve_size);
    trace.mark("soprf_reserve_count");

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
            auto neighbor_set_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block neighbor_val = neighbor_block_set[neighbor_set_index];
            key_builder.resetBase(neighbor_val, alpha);

            for (u32 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    key_builder.setDimension(k);
                    u64 index = neighbor_set_index / exband_element;
                    const auto &prefix_entry = interval_prefix_cache[(index * dimension + k) * 2 + sigma];
                    u32 prefix_size = prefix_entry.size;

                    for (u32 h = 1; h <= num_components; ++h) {
                        component_states[h - 1] = key_builder.lpComponentState(sigma, h);
                    }

                    // u64 r_base_idx = i * dimension * num_components + k * num_components;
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

                            // Key = Neighbor || sigma || k || prefix || alpha || h
                            block final_key = key_builder.hashLpPrefix(component_states[h - 1], prefix_blk);

                            soprf_keys.push_back(final_key);
                            soprf_values.push_back(final_val + simulate_soprf::value(final_key, 1));
                            ++soprf_real_key_size;
                        }
                    }
                }
            }
        }
    }
    trace.count("soprf_raw_keys", soprf_real_key_size);
    if (soprf_keys.size() != soprf_reserve_size || soprf_values.size() != soprf_reserve_size) {
        throw std::runtime_error("Lp sOPRF key reserve count mismatch");
    }
    trace.mark("soprf_kv_build");

    deduplicateKeyValuePairsKeepFirst(soprf_keys, soprf_values);
    soprf_real_key_size = soprf_keys.size();
    trace.count("soprf_dedup_keys", soprf_real_key_size);
    trace.mark("soprf_deduplicate");


    u32 prefixes_size = use_sparse_prefix
        ? prefix_sparse_size_lp_coordinate(delta)
        : static_cast<u32>(std::floor(std::log2(2 * delta / 2 + 1)) + 1);
    std::vector<block> receiver_soprf_output(numBins * 2 * dimension * prefixes_size * num_components);
    //get f_1_j,sigam,k,v,h
    receiver_soprf_output = simulate_soprf::receiveReceiverShares(chl, receiver_soprf_output.size(), soprf_stats);
    trace.count("sim_soprf_slots", receiver_soprf_output.size());
    trace.mark("simulate_soprf_recv");

    //start OKVS
    //as OKVS sender
    u64 receiver_key_size = soprf_real_key_size;
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size = mPaxos_e.size();
    trace.count("okvs_size", okvs_size);
    std::vector<block> okvs_R(okvs_size);
    mPaxos_e.solve<block>(soprf_keys, soprf_values, okvs_R, nullptr, 1);
    trace.mark("okvs_solve");

    coproto::sync_wait(chl.send(receiver_key_size));
    // coproto::sync_wait(chl.send(okvs_R));
    u64 bit_width = 64;
    std::vector<u64> packed_data = pack_okvs(okvs_R, bit_width);
    coproto::sync_wait(chl.send(packed_data));
    trace.mark("okvs_send");
    trace.print();

    return receiver_soprf_output;

}
