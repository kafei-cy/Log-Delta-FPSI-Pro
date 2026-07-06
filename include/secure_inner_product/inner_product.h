#pragma once
#include "common/define.h"
#include "common/global.h"

#include "libOTe/TwoChooseOne/Silent/SilentOtExtSender.h"
#include "libOTe/TwoChooseOne/Silent/SilentOtExtReceiver.h"



//use OLE to compute <a, x>, a and x are vector
void OLESender(bool verbose, const std::vector<u64>& a_vec, Socket &sock, std::vector<u64>& b_vec);

void OLEReceiver(bool verbose, const std::vector<u64>& x_vec, Socket &sock, std::vector<u64>& y_vec);

void InnerProductSender(u32 idx, bool verbose, u64 dimension, u64 numOLEs, const std::vector<u64>& a_vec, Socket &sock, std::vector<u64>& b_vec);

void InnerProductReceiver(u32 idx, bool verbose, u64 dimension, u64 numOLEs, const std::vector<u64>& x_vec, Socket &sock, std::vector<u64> &inner_product);