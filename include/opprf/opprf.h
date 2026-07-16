#pragma once

#include <volePSI/Defines.h>
#include <volePSI/config.h>
#include <volePSI/Paxos.h>
#include <volePSI/SimpleIndex.h>

#include <cryptoTools/Crypto/PRNG.h>
#include <cryptoTools/Network/Channel.h>
#include <cryptoTools/Common/CuckooIndex.h>
#include <cryptoTools/Common/Timer.h>
#include <cryptoTools/Common/BitVector.h>

#include <libOTe/Vole/Silent/SilentVoleReceiver.h>
#include <libOTe/Vole/Silent/SilentVoleSender.h>

#include "common/define.h"
#include "common/global.h"

namespace log_delta::opprf {

enum class Backend {
    Custom,
    RsOpprf,
};

void setBackend(Backend backend);

Backend currentBackend();

} // namespace log_delta::opprf

void opprfSend(std::vector<block> &input, std::vector<block> &input_r, Socket &chl);

void opprfRecv(std::vector<block> &input, Socket &chl, std::vector<block> &output);
