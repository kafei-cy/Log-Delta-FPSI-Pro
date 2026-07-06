#pragma once
#include "common/define.h"
#include "common/global.h"

#include "spatial_hash/spatial_hash_u64.h"
#include "opprf/opprf.h"
#include "prefix_operation/prefix_operation_u64.h"
#include "x25519_hash/curve25519.h"
#include "ecss/ecss.h"
#include "shuffle/separate_shuffle.h"
#include "shuffle/ShuffleU8.h"
#include "ot/simple_silent_ot.h"
#include "peqt/peqt.h"
#include "peqt/ddh_peqt.h"
#include "secure_and/secure_and.h"
#include "soprf/simulate_soprf.h"


//use sOPRF + secure AND
void L_Infty_FPSI_Five(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, simulate_soprf::Stats *soprf_stats = nullptr);
