#pragma once
#include "common/define.h"
#include "common/global.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtSender.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtReceiver.h"

void runSecureAndSender(u64 n, u64 numBins, Socket &chl, BitVector &input, BitVector &output);


void runSecureAndReceiver(u64 n, u64 numBins, Socket &sock, BitVector &input, BitVector &output);