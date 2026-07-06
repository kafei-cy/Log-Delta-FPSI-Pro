#pragma once
#include "common/define.h"
#include "common/global.h"
#include "x25519_hash/curve25519.h"
#include "opprf/opprf.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "dIDG/dIDG.h"
#include "okvs_up/okvs_up.h"


//for OPPRF based L_infty protocol 
std::vector<block> sender_dIDG_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index);

std::vector<block> receiver_dIDG_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num);

// //for sOPRF based L_infty protocol 
std::vector<block> sender_dIDG_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index);

std::vector<block> receiver_dIDG_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num);

// //for OPPRF based L_p protocol 
std::vector<block> sender_dIDG_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index);

std::vector<block> receiver_dIDG_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num);


// //for sOPRF based L_p protocol 
std::vector<block> sender_dIDG_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index);

std::vector<block> receiver_dIDG_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num);