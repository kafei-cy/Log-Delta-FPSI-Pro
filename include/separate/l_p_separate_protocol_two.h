#pragma once
#include "common/define.h"
#include "common/global.h"

#include "dIDG/dIDG_with_opprf_or_soprf.h"
#include "opprf/opprf.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "x25519_hash/curve25519.h"
#include "ecss/ecss.h"
#include "shuffle/separate_shuffle.h"
#include "shuffle/ShuffleU8.h"
#include "shuffle/Shuffle_block.h"
#include "ot/simple_silent_ot.h"
#include "apart/l_p_tools.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "interval_fuzzy_matching/ss_ifmat.h"

/**
 * Helper: Reorder Data Layout for ECIPS
 * Source Layout: [Bin] -> [Sigma] -> [Dim] -> [Prefix] 
 * Target Layout: [Bin] -> [Dim] -> [Sigma] -> [Prefix] (and use v to include "v" and "sigma")
 */

 //use dIDG
//use opprf + ecips, first PS then IFmat
void L_P_FPSI_separate_two(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, u32 p_norm, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, u64 &receiver_soprf_num, simulate_soprf::Stats *soprf_stats = nullptr, simulate_ecss::Stats *ecss_stats = nullptr);
