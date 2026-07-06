#pragma once
#include "common/define.h"
#include "common/global.h"

//get c^k_n
u64 nCr(u32 n, u32 k);

//get pow
u64 ipow(u64 base, u32 exp);


//for vector<vector> input change
std::vector<std::vector<u64>> change_input_2d(const std::vector<std::vector<u64>>& input, u32 numBins, u32 dimension, u32 prefixes_size);
//for vector input change
std::vector<u64> change_input_1d( const std::vector<u64>& input, u32 numBins, u32 dimension, u32 prefixes_size);
