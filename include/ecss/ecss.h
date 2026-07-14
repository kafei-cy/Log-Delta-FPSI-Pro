#pragma once
#include "common/define.h"
#include "common/global.h"

#include "shuffle/separate_shuffle.h"
#include "circuit/circuit.h"
#include "ot/simple_silent_ot.h"
#include "ot/l_choose_one_ot.h"
#include "secure_inner_product/inner_product.h"

//circuit.h has the ssPEQT and "secure and" operation


std::vector<u64> batchShareTrans(const BitVector& input_set, u64 prefixes_size);

void sender_ecs(std::vector<block> &sender_input, u32 numBins, u32 delta, u32 dimension, Socket &chl);

void receiver_ecs(std::vector<block> &receiver_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &receiver_output);


void sender_ecss(std::vector<block> &sender_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &sender_output);

void receiver_ecss(std::vector<block> &receiver_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &receiver_output);


void sender_ecips(const std::vector<std::vector<u64>> &a0, const std::vector<u64> &a2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &sender_output);

void receiver_ecips(const std::vector<std::vector<u64>> &b0, const std::vector<std::vector<u64>> &b1, const std::vector<u64> &b2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &receiver_output);

void sender_ecips_flat(const std::vector<u64> &a0, const std::vector<u64> &a2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &sender_output);

void receiver_ecips_flat(const std::vector<u64> &b0, const std::vector<u64> &b1, const std::vector<u64> &b2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &receiver_output);
