#pragma once

#include "common/define.h"
#include "common/global.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtSender.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtReceiver.h"
#include "x25519_hash/curve25519.h" 

/**
 * @brief 1-out-of-N OT Sender (where N = 2^k)
 * @param numOTs: number of OTs
 * @param k: log2(N), e.g., k=4 for 1-out-of-16
 * @param messages: flattened vector of messages, size = numOTs * (1<<k)
 * @param chl: active network channel
 * @param real_message_size: the value of L, equal to prefixes_size
 * 
 */
void run_N_Sender(u64 numOTs, u64 k, const std::vector<u64> &messages, Socket &chl, u64 real_message_size);

/**
 * @brief 1-out-of-N OT Receiver
 * @param numOTs: number of OTs
 * @param k: log2(N)
 * @param choices: vector of choices, values in [0, 2^k - 1]
 * @param received_messages: output vector, size = numOTs
 * @param chl: active network channel
 * @param real_message_size: the value of L, equal to prefixes_size
 */
void run_N_Receiver(u64 numOTs, u64 k, const std::vector<u64> &choices, std::vector<u64> &received_messages, Socket &chl, u64 real_message_size);