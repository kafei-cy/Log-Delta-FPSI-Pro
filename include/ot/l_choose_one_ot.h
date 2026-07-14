#pragma once

#include "common/define.h"
#include "common/global.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtSender.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtReceiver.h"
#include "x25519_hash/curve25519.h" 

/**
 * @brief 1-out-of-N OT Sender built from k binary OTs.
 * @param numOTs: number of OTs
 * @param k: number of choice bits, e.g., k=4 can encode up to 16 choices
 * @param messages: flattened vector of messages, size = numOTs * real_message_size
 * @param chl: active network channel
 * @param real_message_size: real N, equal to prefixes_size
 * 
 */
void run_N_Sender(u64 numOTs, u64 k, const std::vector<u64> &messages, Socket &chl, u64 real_message_size);

/**
 * @brief 1-out-of-N OT Receiver
 * @param numOTs: number of OTs
 * @param k: number of choice bits
 * @param choices: vector of choices, valid payload choices are in [0, real_message_size - 1]
 * @param received_messages: output vector, size = numOTs
 * @param chl: active network channel
 * @param real_message_size: real N, equal to prefixes_size
 */
void run_N_Receiver(u64 numOTs, u64 k, const std::vector<u64> &choices, std::vector<u64> &received_messages, Socket &chl, u64 real_message_size);
