#include "apart/l_p_tools.h"

using namespace oc;


u64 nCr(u32 n, u32 k) {
    if (k > n) return 0;
    if (k == 0 || k == n) return 1;
    if (k > n / 2) k = n - k;
    u64 res = 1;
    for (u32 i = 1; i <= k; ++i) {
        res = res * (n - i + 1) / i;
    }
    return res;
}


u64 ipow(u64 base, u32 exp) {
    u64 res = 1;
    for (; exp > 0; exp >>= 1) {
        if (exp & 1) res *= base;
        base *= base;
    }
    return res;
}

std::vector<std::vector<u64>> change_input_2d(const std::vector<std::vector<u64>>& input, u32 numBins, u32 dimension, u32 prefixes_size) {

    u64 total_rows = input.size();
    const size_t row_width = input.empty() ? 0 : input.front().size();
    std::vector<std::vector<u64>> output(total_rows, std::vector<u64>(row_width));

    u64 src_idx = 0;
    for (u32 i = 0; i < numBins; ++i) {
        for (u32 sigma = 0; sigma < 2; ++sigma) {
            for (u32 k = 0; k < dimension; ++k) {
                for (u32 v = 0; v < prefixes_size; ++v) {

                    u64 dst_idx = i * (dimension * 2 * prefixes_size) + k * (2 * prefixes_size) + sigma * (prefixes_size) + v;

                    output[dst_idx] = input[src_idx];
                    src_idx++;

                }
            }
        }
    }
    return output;
}


std::vector<u64> change_input_1d( const std::vector<u64>& input, u32 numBins, u32 dimension, u32 prefixes_size) {

    u64 total_rows = input.size();
    std::vector<u64> output(total_rows);

    u64 src_idx = 0;
    for (u32 i = 0; i < numBins; ++i) {
        for (u32 sigma = 0; sigma < 2; ++sigma) {
            for (u32 k = 0; k < dimension; ++k) {
                for (u32 v = 0; v < prefixes_size; ++v) {
                    
                    u64 dst_idx = i * (dimension * 2 * prefixes_size) + k * (2 * prefixes_size) + sigma * (prefixes_size) + v;
                    
                    output[dst_idx] = input[src_idx];
                    src_idx++;
                }
            }
        }
    }
    return output;
}
