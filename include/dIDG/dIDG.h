#pragma once
#include "common/define.h"
#include "common/global.h"

#include "ecss/ecss.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "x25519_hash/curve25519.h"
#include "dIDG/tool.h"
#include "ecss/simulate_ecss.h"
#include "soprf/simulate_soprf.h"


const block sk_sender = block(0x24d6ef07e80e02fe, 0xae4a126a03645044);
const block sk_receiver = block(0x66a1ef62af936474, 0xb59c989fb33404d3);

//sOPRF + ECSS
/**
 * @param[numElements_m]: sender set size
 * @param[numElements_n]: receiver set size
 */
// Always uses simulated sOPRF. When soprf_stats is non-null, the caller can
// subtract measured simulation cost and add the theoretical sOPRF cost.
void dIDGSender(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<block> &id_Q, simulate_soprf::Stats *soprf_stats = nullptr, simulate_ecss::Stats *ecss_stats = nullptr, bool use_sparse_prefix = false);

// Always uses simulated sOPRF. nullptr keeps legacy raw two-process tests
// source-compatible; makePair benchmarks pass stats for adjusted reporting.
void dIDGReceiver(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<block> &id_W, u64 &receiver_soprf_num, simulate_soprf::Stats *soprf_stats = nullptr, simulate_ecss::Stats *ecss_stats = nullptr, bool use_sparse_prefix = false);
