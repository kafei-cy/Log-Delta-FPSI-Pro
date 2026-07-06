#pragma once

#include <volePSI/Defines.h>
#include <volePSI/config.h>
#include <volePSI/Paxos.h>


#include "common/global.h"
#include "common/define.h"


u64 max_t_i(u64 x_l, u64 d);

void prefix_trie(u64 x_l, u64 x_r, std::vector<block> &prefixes);

void prefix_path(u64 w, u32 delta,std::vector<block> &prefixes_recv);

void prefix_path_plus(u64 w, u64 prefix_size, std::vector<block> &prefixes_recv);