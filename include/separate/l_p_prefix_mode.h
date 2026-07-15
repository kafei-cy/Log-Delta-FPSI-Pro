#pragma once

#include "common/define.h"
#include "prefix_operation/prefix_operation_u64.h"

#include <atomic>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace log_delta::separate_lp {

inline std::atomic<bool> g_use_sparse_prefix{true};

inline void setUseSparsePrefix(bool use_sparse)
{
    g_use_sparse_prefix.store(use_sparse, std::memory_order_relaxed);
}

inline bool useSparsePrefix()
{
    return g_use_sparse_prefix.load(std::memory_order_relaxed);
}

inline const char *prefixModeName()
{
    return useSparsePrefix() ? "sparse" : "full";
}

inline bool parsePrefixMode(const std::string &mode)
{
    if (mode == "sparse") return true;
    if (mode == "full") return false;
    throw std::runtime_error("unknown -prefix mode: " + mode);
}

inline u32 coordinatePrefixSize(u32 delta)
{
    if (useSparsePrefix()) {
        return prefix_sparse_size_lp_coordinate(delta);
    }
    return static_cast<u32>(std::floor(std::log2(delta + 1.0))) + 1;
}

inline void coordinatePrefixPath(u64 value, u32 delta, std::vector<block> &prefixes)
{
    if (useSparsePrefix()) {
        prefix_path_sparse_lp_coordinate(value, delta, prefixes);
    } else {
        prefix_path_plus(value, coordinatePrefixSize(delta), prefixes);
    }
}

} // namespace log_delta::separate_lp
