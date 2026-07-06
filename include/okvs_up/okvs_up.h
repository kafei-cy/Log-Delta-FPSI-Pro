#pragma once

#include "common/define.h"
#include "common/global.h"


u64 calc_packed_size(u64 num_blocks, u32 bit_width);

std::vector<u64> pack_okvs(const std::vector<block>& source, u32 bit_width);

void unpack_okvs(const std::vector<u64>& source, std::vector<block>& dest, u32 bit_width);
