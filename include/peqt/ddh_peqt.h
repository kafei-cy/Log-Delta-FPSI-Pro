#pragma once

#include "common/define.h"
#include "common/global.h"
#include "x25519_hash/curve25519.h"


void genPermutation(u32 size, std::vector<u32> &pi);

void SendEC25519Points(Socket &chl, std::vector<EC25519Point> &vecA, u32 numThreads = 1);

void ReceiveEC25519Points(Socket &chl, std::vector<EC25519Point> &vecA, u32 numThreads = 1);


/**
 * PEQT Sender from DDH
 * 
 * 
 * @param numPEQTs: num of peqt
 * @param sock: chl
 * @param sender_inputs: x
 */
void runDdhPeqtSender(u64 numPEQTs, Socket &chl, std::vector<block>& sender_inputs);

/**
 * PEQT Receiver from DDH
 * 
 * Receiver input x，get F(k, x)。
 * 
 * @param numPEQTs: input size
 * @param sock: chl
 * @param inputs: y
 * @param outputs: peqt result, if x == y, output 1 else output 0
 */
void runDdhPeqtReceiver(u64 numPEQTs, Socket &chl, std::vector<block> &receiver_inputs, BitVector &receiver_outputs);