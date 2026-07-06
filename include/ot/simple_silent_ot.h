#pragma once

#include "common/define.h"
#include "common/global.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtSender.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtReceiver.h"


void runSilentOTSender(u64 numOTs, Socket &sock, std::vector<block> m0_vec, std::vector<block> m1_vec);

void runSilentOTReceiver(u64 numOTs, Socket &sock, BitVector real_choice_vec, std::vector<block> &output_vec);