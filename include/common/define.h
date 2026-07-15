#pragma once

#include "cryptoTools/Common/Defines.h"
#include "cryptoTools/Common/Matrix.h"
#include "cryptoTools/Common/BitVector.h"
#include "cryptoTools/Crypto/PRNG.h"
#include "cryptoTools/Network/Channel.h"
#include "coproto/Socket/AsioSocket.h"
#include "cryptoTools/Common/Timer.h"
#include "cryptoTools/Common/CLP.h"
#include "cryptoTools/Common/block.h"
#include "cryptoTools/Common/Aligned.h"
#include "cryptoTools/Crypto/AES.h"
#include "cryptoTools/Common/CuckooIndex.h"

#include "volePSI/Defines.h"
#include "volePSI/Paxos.h"
#include "volePSI/SimpleIndex.h"
#include "coproto/coproto.h"


#include <span>
#include <vector>

using u64 = oc::u64;
using u32 = oc::u32;
using u16 = oc::u16;
using u8 = oc::u8;

using i64 = oc::i64;
using i32 = oc::i32;
using i16 = oc::i16;
using i8 = oc::i8;

using block  = oc::block;
constexpr u16 PORT = 1212;

template<typename T>
using span = std::span<T>;
template<typename T>
using mMatrix = oc::Matrix<T>;
template<typename T>
using MatrixView = oc::MatrixView<T>;

template<typename T>
using Paxos = volePSI::Paxos<T>;

using PaxosParam = volePSI::PaxosParam;

enum Mode {
    Sender = 1,
    Receiver = 2
    //Dual = 3
};

struct RequiredBase
{
    u64 mNumSend;
    oc::BitVector mRecvChoiceBits;
};

using BitVector = oc::BitVector;
using PRNG = oc::PRNG;
using Socket = coproto::Socket;
using Proto = coproto::task<void>;
// using sysRandomSeed = oc::sysRandomSeed;

constexpr u64 binSize = 1 << 13;
constexpr u64 fieldBits = 5;

constexpr u8 gPaxosBuildRowSize = 32;
constexpr u8 mWeight = 3;
constexpr u8 ssp = 40;
