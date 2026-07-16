#pragma once

#include "common/define.h"
#include "prefix_operation/prefix_operation_u64.h"

#include <cmath>
#include <vector>

namespace log_delta::apart_prefix {

inline bool useSparsePrefix()
{
    return false;
}

inline u32 liPrefixSize(u32 delta)
{
    return static_cast<u32>(std::floor(std::log2(2 * delta + 1)) + 1);
}

inline u32 lpPrefixSize(u32 delta)
{
    return static_cast<u32>(std::floor(std::log2(delta + 1)) + 1);
}

inline void lpPrefixPath(u64 value, u32, u32 prefix_size, std::vector<block> &prefixes)
{
    prefix_path_plus(value, prefix_size, prefixes);
}

} // namespace log_delta::apart_prefix
