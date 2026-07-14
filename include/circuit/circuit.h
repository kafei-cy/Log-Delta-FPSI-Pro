#pragma once

#include <volePSI/GMW/Gmw.h>
#include <volePSI/config.h>
#include <volePSI/SimpleIndex.h>

#include <cryptoTools/Network/Channel.h>
#include <cryptoTools/Common/CuckooIndex.h>
#include <cryptoTools/Common/BitVector.h>
#include <cryptoTools/Circuit/BetaCircuit.h>
#include <cryptoTools/Circuit/Gate.h>
#include "common/define.h"
#include "common/global.h"


using BetaCircuit = oc::BetaCircuit;
using BetaBundle = oc::BetaBundle;
using GateType = oc::GateType;



BetaCircuit isOneCircuit(u64 n);

void ssPEQTsend(u32 keyBitLength, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads = 1);

void ssPEQTrecv(u32 keyBitLength, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads = 1);

u32 ssPEQTStatKeyBitLength(u64 numComparisons, u32 statisticalSecurity = 40);

u32 ssPEQTKeyByteLength(u32 keyBitLength);

void setSSPEQTMatrixRow(mMatrix<u8> &matrix, u64 row, u64 value, u32 keyByteLength);

void mfiANDsend(u32 dimension_k, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads = 1);

void mfiANDrecv(u32 dimension_k, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads = 1);

// void mfiANDsend(u32 keyBitLength, u32 offset_j, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath);

// void mfiANDrecv(u32 keyBitLength, u32 offset_j, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath);

// void ssPEQTsend(u32 keyBitLength, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath);

// void ssPEQTrecv(u32 keyBitLength, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath)
