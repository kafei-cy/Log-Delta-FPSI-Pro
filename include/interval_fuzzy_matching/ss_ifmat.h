#pragma once

#include "common/define.h"
#include "common/global.h"
#include "x25519_hash/curve25519.h"
#include "opprf/opprf.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "apart/l_p_tools.h"
#include "circuit/circuit.h"
#include "peqt/ddh_peqt.h"



void ssIFmatSender(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, BitVector &output);


void ssIFmatReceiver(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, BitVector &output);


void IFmatSender(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set);


void IFmatReceiver(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, BitVector &output);