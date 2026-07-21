#pragma once
#include "common/define.h"
#include "common/global.h"

#include "ecss/ecss.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "common/hash.h"
#include "dIDG/tool.h"
#include "ecss/ecss_runtime.h"
#include "soprf/soprf_runtime.h"


const block sk_sender = block(0x24d6ef07e80e02fe, 0xae4a126a03645044);
const block sk_receiver = block(0x66a1ef62af936474, 0xb59c989fb33404d3);

//sOPRF + ECSS
/**
 * @param[numElements_m]: sender set size
 * @param[numElements_n]: receiver set size
 */
// When soprf_stats is non-null, the caller can build adjusted sOPRF metrics.
void dIDGSender(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<block> &id_Q, soprf_runtime::Stats *soprf_stats = nullptr, ecss_runtime::Stats *ecss_stats = nullptr, bool use_sparse_prefix = false);

// nullptr keeps raw two-process tests source-compatible; makePair benchmarks
// pass stats for adjusted reporting.
void dIDGReceiver(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<block> &id_W, u64 &receiver_soprf_num, soprf_runtime::Stats *soprf_stats = nullptr, ecss_runtime::Stats *ecss_stats = nullptr, bool use_sparse_prefix = false);
