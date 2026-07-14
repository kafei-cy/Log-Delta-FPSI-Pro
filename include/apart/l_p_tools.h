#pragma once
#include "common/define.h"
#include "common/global.h"

//get c^k_n
u64 nCr(u32 n, u32 k);

//get pow
u64 ipow(u64 base, u32 exp);

inline u64 lp_prefix_bound(const block &prefix, u32 sigma)
{
    const u64 prefix_value = prefix.mData[1];
    const u64 prefix_shift = prefix.mData[0];
    u64 bound = prefix_value << prefix_shift;
    if (sigma == 0) {
        const u64 mask = (prefix_shift >= 64) ? 0xFFFFFFFFFFFFFFFFULL : ((1ULL << prefix_shift) - 1);
        bound |= mask;
    }
    return bound;
}

inline u64 lp_abs_distance(u64 lhs, u64 rhs)
{
    return (lhs > rhs) ? (lhs - rhs) : (rhs - lhs);
}

inline void fill_lp_distance_basis(u32 p_norm, u64 dist, u64 *dst)
{
    if (p_norm == 1) {
        dst[0] = dist;
        dst[1] = 1;
        return;
    }

    if (p_norm == 2) {
        dst[0] = dist * dist;
        dst[1] = 2 * dist;
        dst[2] = 1;
        return;
    }

    for (u32 h = 0; h <= p_norm; ++h) {
        dst[h] = nCr(p_norm, h) * ipow(dist, p_norm - h);
    }
}

inline u64 ecips_row_index(u64 bin_idx, u64 dimension_idx, u64 sigma, u64 prefix_idx, u64 dimension, u64 prefixes_size)
{
    return bin_idx * (dimension * 2 * prefixes_size) + dimension_idx * (2 * prefixes_size) + sigma * prefixes_size + prefix_idx;
}

//for vector<vector> input change
std::vector<std::vector<u64>> change_input_2d(const std::vector<std::vector<u64>>& input, u32 numBins, u32 dimension, u32 prefixes_size);
//for vector input change
std::vector<u64> change_input_1d( const std::vector<u64>& input, u32 numBins, u32 dimension, u32 prefixes_size);
