#pragma once
#include "common/define.h"
#include "common/global.h"


void RunIdealECSS(u32 numElements, u32 dimension, const std::vector<std::vector<block>>& structure_ref, 
                  const std::vector<block>& input_A, const std::vector<block>& input_B, 
                  std::vector<block>& out_share_A, std::vector<block>& out_share_B);