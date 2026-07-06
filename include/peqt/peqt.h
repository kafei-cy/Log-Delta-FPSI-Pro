#pragma once

#include "common/define.h"
#include "common/global.h"

#include "volePSI/RsOprf.h"
#include "volePSI/RsOpprf.h"


/**
 * PEQT Sender from RsOprf
 * 
 * 
 * @param numPEQTs: num of oprf
 * @param sock: chl
 * @param sender_inputs: x
 */
void runPeqtSender(u64 numPEQTs, Socket &sock, std::vector<block>& sender_inputs);

/**
 * PEQT Receiver from RsOprf
 * 
 * Receiver input x，get F(k, x)。
 * 
 * @param numPEQTs: input size
 * @param sock: chl
 * @param inputs: y
 * @param outputs: peqt result, if x == y, output 1 else output 0
 */
void runPeqtReceiver(u64 numPEQTs, Socket &sock, std::vector<block> &receiver_inputs, BitVector &receiver_outputs);