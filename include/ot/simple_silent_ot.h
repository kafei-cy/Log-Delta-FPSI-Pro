#pragma once

#include "common/define.h"
#include "common/global.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtSender.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtReceiver.h"


void runSilentOTSender(u64 numOTs, Socket &sock, const std::vector<block> &m0_vec, const std::vector<block> &m1_vec);

void runSilentOTReceiver(u64 numOTs, Socket &sock, const BitVector &real_choice_vec, std::vector<block> &output_vec);
