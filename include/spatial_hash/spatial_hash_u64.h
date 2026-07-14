#pragma once
#include "common/define.h"
#include "common/global.h"
#include "x25519_hash/curve25519.h"
#include "opprf/opprf.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "okvs_up/okvs_up.h"
#include "soprf/simulate_soprf.h"


void ceil_vec(std::vector<u64> &input_set, std::vector<block> &output_set, u64 delta, u64 dimension);

std::vector<u64> preprocess(const std::vector<u64>& input, u64 dimension, u64 delta);

void neighbor(std::vector<u64> &input_set, std::vector<block> &output_set, std::vector<u64> &exband_set, u64 delta, u64 dimension);

//for OPPRF based L_infty protocol 
std::vector<block> sender_spatial_hash_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix = true);

std::vector<block> receiver_spatial_hash_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, bool use_sparse_prefix = true, bool fill_simple_item_index = true);

//for sOPRF based L_infty protocol 
std::vector<block> sender_spatial_hash_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, simulate_soprf::Stats *soprf_stats = nullptr, bool use_sparse_prefix = true);

std::vector<block> receiver_spatial_hash_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, simulate_soprf::Stats *soprf_stats = nullptr, bool fill_simple_item_index = true, bool use_sparse_prefix = true);

//for OPPRF based L_p protocol 
std::vector<block> sender_spatial_hash_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, bool use_sparse_prefix = true);

std::vector<block> receiver_spatial_hash_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, bool fill_simple_item_index = true, bool use_sparse_prefix = true);


//for sOPRF based L_p protocol 
std::vector<block> sender_spatial_hash_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index, simulate_soprf::Stats *soprf_stats = nullptr, bool use_sparse_prefix = true);

std::vector<block> receiver_spatial_hash_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, simulate_soprf::Stats *soprf_stats = nullptr, bool fill_simple_item_index = true, bool use_sparse_prefix = true);
