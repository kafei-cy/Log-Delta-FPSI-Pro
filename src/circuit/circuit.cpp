#include "circuit/circuit.h"

#include <algorithm>
#include <cstring>

using namespace oc;


BetaCircuit isOneCircuit(u64 bits)
{
    BetaCircuit cd;

    BetaBundle a(bits);

    cd.addInputBundle(a);

    //for (u64 i = 1; i < bits; ++i)
    //    cd.addGate(a.mWires[i], a.mWires[i], oc::GateType::Nxor, a.mWires[i]);
    for (u64 i = 0; i < bits; ++i){
        //cd.addCopy(a.mWires[i]);
    }
    

    u64 step = 1;

    while (step < bits)
    {
        //std::cout << "\n step " << step << std::endl;
        for (u64 i = 0; i + step < bits; i += step * 2)
        {
            //std::cout << "a[" << i << "] &= a[" << (i + step) << "]" << std::endl;
            cd.addGate(a.mWires[i], a.mWires[i + step], oc::GateType::And, a.mWires[i]);
        }

        step *= 2;
    }
    //cd.addOutputBundle()
    a.mWires.resize(1);
    cd.mOutputs.push_back(a);

    cd.levelByAndDepth();

    return cd;
}

void ssPEQTsend(u32 keyBitLength, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads){

    PRNG prng(sysRandomSeed());
    volePSI::BetaCircuit cir = volePSI::isZeroCircuit(keyBitLength);
    volePSI::Gmw cmp;
    cmp.init(mLabel.rows(), cir, numThreads, 0, prng.get());
    cmp.implSetInput(0, mLabel, mLabel.cols());
    coproto::sync_wait(cmp.run(chl));
    
    mMatrix<u8> mOut;
    mOut.resize(mLabel.rows(), 1);
    cmp.getOutput(0, mOut);
    
    out.resize(mLabel.rows());
    for (u32 i = 0; i < mLabel.rows(); ++i){
        out[i] = mOut(i, 0) & 1;
    }      

}



void ssPEQTrecv(u32 keyBitLength, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads){


    PRNG prng(sysRandomSeed());
    // call gmw
    volePSI::BetaCircuit cir = volePSI::isZeroCircuit(keyBitLength);
    volePSI::Gmw cmp;
    cmp.init(mLabel.rows(), cir, numThreads, 1, prng.get());
    cmp.setInput(0, mLabel);
    coproto::sync_wait(cmp.run(chl));
    
    mMatrix<u8> mOut;
    mOut.resize(mLabel.rows(), 1);
    cmp.getOutput(0, mOut);
    
    // get the final output
    out.resize(mLabel.rows());
    for (u32 i = 0; i < mLabel.rows(); ++i){
        out[i] = mOut(i, 0) & 1;
    }    

}

u32 ssPEQTStatKeyBitLength(u64 numComparisons, u32 statisticalSecurity)
{
    const u64 safeComparisons = std::max<u64>(1, numComparisons);
    const u64 bits = static_cast<u64>(statisticalSecurity) + oc::log2ceil(safeComparisons);
    return static_cast<u32>(std::min<u64>(64, bits));
}

u32 ssPEQTKeyByteLength(u32 keyBitLength)
{
    return static_cast<u32>(oc::divCeil(keyBitLength, 8));
}

void setSSPEQTMatrixRow(mMatrix<u8> &matrix, u64 row, u64 value, u32 keyByteLength)
{
    std::memcpy(matrix.data() + row * keyByteLength, &value, keyByteLength);
}


void mfiANDsend(u32 dimension_k, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads){

    PRNG prng(sysRandomSeed());
    volePSI::BetaCircuit cir = isOneCircuit(dimension_k);
    volePSI::Gmw cmp;
    cmp.init(mLabel.rows(), cir, numThreads, 0, prng.get());
    cmp.implSetInput(0, mLabel, mLabel.cols());
    coproto::sync_wait(cmp.run(chl));
    
    mMatrix<u8> mOut;
    mOut.resize(mLabel.rows(), 1);
    cmp.getOutput(0, mOut);
    
    out.resize(mLabel.rows());
    for (u32 i = 0; i < mLabel.rows(); ++i){
        out[i] = mOut(i, 0) & 1;
    }      

}

void mfiANDrecv(u32 dimension_k, mMatrix<u8> &mLabel, BitVector &out, Socket& chl, u32 numThreads){

    PRNG prng(sysRandomSeed());
    // call gmw
    volePSI::BetaCircuit cir = isOneCircuit(dimension_k);
    volePSI::Gmw cmp;
    cmp.init(mLabel.rows(), cir, numThreads, 1, prng.get());
    cmp.setInput(0, mLabel);
    coproto::sync_wait(cmp.run(chl));
    
    mMatrix<u8> mOut;
    mOut.resize(mLabel.rows(), 1);
    cmp.getOutput(0, mOut);
    
    // get the final output
    out.resize(mLabel.rows());
    for (u32 i = 0; i < mLabel.rows(); ++i){
        out[i] = mOut(i, 0) & 1;
    }   

}


// void ssPEQTsend(u32 keyBitLength, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath)
// {
//     PRNG prng(sysRandomSeed());
//     u32 numElements = mLabel.rows();
//     //assert(keyBitLength < 65);

//     // call gmw
//     volePSI::BetaCircuit cir = volePSI::isZeroCircuit(keyBitLength);
//     volePSI::Gmw cmp;
//     cmp.init(mLabel.rows(), cir, numThreads, 1, prng.get());
       
//     std::vector<block> a, b, c, d;
//     u64 numTriples = cmp.mNumOts / 2;
    
//     a.resize(numTriples / 128, ZeroBlock);
//     b.resize(numTriples / 128, ZeroBlock);
//     c.resize(numTriples / 128, ZeroBlock);
//     d.resize(numTriples / 128, ZeroBlock);
    
//     std::ifstream tripleFile;
//     if (!triplePath.empty()){
//         tripleFile.open(triplePath, std::ios::binary | std::ios::in);
//         if (!tripleFile.is_open()){
//             std::cout << "Error opening file " << triplePath << ", using fallback triples send" << std::endl;
//         }
//     }
//     if (tripleFile.is_open()){
//         tripleFile.read((char*)a.data(), a.size() * sizeof(block));
//         tripleFile.read((char*)b.data(), b.size() * sizeof(block));
//         tripleFile.read((char*)c.data(), c.size() * sizeof(block));
//         tripleFile.read((char*)d.data(), d.size() * sizeof(block));
//     }    
//     cmp.setTriples(a, b, c, d);    
//     cmp.setInput(0, mLabel);
//     coproto::sync_wait(cmp.run(chl));
    
//     mMatrix<u8> mOut;
//     mOut.resize(numElements, 1);
//     cmp.getOutput(0, mOut);
    
//     // get the final output
//     out.resize(numElements);
//     for (u32 i = 0; i < numElements; ++i){
//         out[i] = mOut(i, 0) & 1;
//     }    
//     return;
// }

// void ssPEQTrecv(u32 keyBitLength, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath)
// {
//     PRNG prng(sysRandomSeed());
//     u32 numElements = mLabel.rows();  
//     //assert(keyBitLength < 65);

//     volePSI::BetaCircuit cir = volePSI::isZeroCircuit(keyBitLength);
//     volePSI::Gmw cmp;
//     cmp.init(mLabel.rows(), cir, numThreads, 0, prng.get());
//     cmp.implSetInput(0, mLabel, mLabel.cols());;
    
//     std::vector<block> a, b, c, d;
//     u64 numTriples = cmp.mNumOts / 2;
//     a.resize(numTriples / 128, ZeroBlock);
//     b.resize(numTriples / 128, ZeroBlock);
//     c.resize(numTriples / 128, ZeroBlock);
//     d.resize(numTriples / 128, ZeroBlock);

//     std::ifstream tripleFile;
//     if (!triplePath.empty()){
//         tripleFile.open(triplePath, std::ios::binary | std::ios::in);
//         if (!tripleFile.is_open()){
//             std::cout << "Error opening file " << triplePath << ", using fallback triples" << std::endl;
//         }
//     }

//     if (tripleFile.is_open()){
//         tripleFile.read((char*)a.data(), a.size() * sizeof(block));
//         tripleFile.read((char*)b.data(), b.size() * sizeof(block));
//         tripleFile.read((char*)c.data(), c.size() * sizeof(block));
//         tripleFile.read((char*)d.data(), d.size() * sizeof(block));
//     }
//     cmp.setTriples(a, b, c, d);    
  
//     coproto::sync_wait(cmp.run(chl));
    
//     mMatrix<u8> mOut;
//     mOut.resize(numElements, 1);
//     cmp.getOutput(0, mOut);
    
//     out.resize(numElements);
//     for (u32 i = 0; i < numElements; ++i){
//         out[i] = mOut(i, 0) & 1;
//     }        
  
//     return;  
// }


/**
 * 
 * BitVector tmp(dimension);
 * u32 byte_len = tmp.sizeBytes();
 * mMatrix<u8> a0Martix(numBins * max_bin_size , byte_len);
 * 
 * u32 keyBitLength = 64;
 * mfiANDsend(keyBitLength, dimension, BitVecOutPut , a0Martix, chl, numThreads, triplePath);
 * 
 */

// void mfiANDsend(u32 keyBitLength, u32 offset_j, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath)
// {
//     PRNG prng(sysRandomSeed());
//     u32 numBins = mLabel.rows();

//     // call gmw
//     BetaCircuit cir = isOneCircuit(offset_j);
//     volePSI::Gmw cmp;
//     cmp.init(mLabel.rows(), cir, numThreads, 1, prng.get());
       
//     std::vector<block> a, b, c, d;
//     u64 numTriples = cmp.mNumOts / 2;
    
//     a.resize(numTriples / 128, ZeroBlock);
//     b.resize(numTriples / 128, ZeroBlock);
//     c.resize(numTriples / 128, ZeroBlock);
//     d.resize(numTriples / 128, ZeroBlock);
    
//     std::ifstream tripleFile;
//     if (!triplePath.empty()){
//         tripleFile.open(triplePath, std::ios::binary | std::ios::in);
//         if (!tripleFile.is_open()){
//             std::cout << "Error opening file " << triplePath << ", using fallback triples send" << std::endl;
//         }
//     }


//     if (tripleFile.is_open()){
//         volePSI::BetaCircuit cir = volePSI::isZeroCircuit(keyBitLength);
//         // change numCostTriples = oc::divCeil(CT_size, 128) * 128 * cir.mNonlinearGateCount;
//         u64 numCostTriples = oc::divCeil(numBins * offset_j, 128) * 128 * cir.mNonlinearGateCount;
//         tripleFile.seekg(numCostTriples / 128 * sizeof(block) * 4);

//         tripleFile.read((char*)a.data(), a.size() * sizeof(block));
//         tripleFile.read((char*)b.data(), b.size() * sizeof(block));
//         tripleFile.read((char*)c.data(), c.size() * sizeof(block));
//         tripleFile.read((char*)d.data(), d.size() * sizeof(block));
//     }    
//     cmp.setTriples(a, b, c, d);    
    
    
//     cmp.setInput(0, mLabel);
//     coproto::sync_wait(cmp.run(chl));
    
//     mMatrix<u8> mOut;
//     mOut.resize(numBins, 1);
//     cmp.getOutput(0, mOut);
    
//     // get the final output
//     out.resize(numBins);
//     for (u32 i = 0; i < numBins; ++i){
//         out[i] = mOut(i, 0) & 1;
//     }    
    
//    return;
// }

// void mfiANDrecv(u32 keyBitLength, u32 offset_j, BitVector &out, mMatrix<u8> &mLabel, Socket& chl, u32 numThreads, std::string triplePath)
// {
//     PRNG prng(sysRandomSeed());
//     u32 numBins = mLabel.rows();


//     BetaCircuit cir = isOneCircuit(offset_j);
//     volePSI::Gmw cmp;
//     cmp.init(mLabel.rows(), cir, numThreads, 0, prng.get());
//     cmp.implSetInput(0, mLabel, mLabel.cols());;
    
//     std::vector<block> a, b, c, d;
//     u64 numTriples = cmp.mNumOts / 2;
//     a.resize(numTriples / 128, ZeroBlock);
//     b.resize(numTriples / 128, ZeroBlock);
//     c.resize(numTriples / 128, ZeroBlock);
//     d.resize(numTriples / 128, ZeroBlock);

//     std::ifstream tripleFile;
//     if (!triplePath.empty()){
//         tripleFile.open(triplePath, std::ios::binary | std::ios::in);
//         if (!tripleFile.is_open()){
//             std::cout << "Error opening file " << triplePath << ", using fallback triples" << std::endl;
//         }
//     }

//     if (tripleFile.is_open()){
//         volePSI::BetaCircuit cir = volePSI::isZeroCircuit(keyBitLength);
//         u64 numCostTriples = oc::divCeil(numBins * offset_j, 128) * 128 * cir.mNonlinearGateCount;
//         tripleFile.seekg(numCostTriples / 128 * sizeof(block) * 4);
        
//         tripleFile.read((char*)a.data(), a.size() * sizeof(block));
//         tripleFile.read((char*)b.data(), b.size() * sizeof(block));
//         tripleFile.read((char*)c.data(), c.size() * sizeof(block));
//         tripleFile.read((char*)d.data(), d.size() * sizeof(block));
//     }
//     cmp.setTriples(a, b, c, d);    
  
//     coproto::sync_wait(cmp.run(chl));
    
//     mMatrix<u8> mOut;
//     mOut.resize(numBins, 1);
//     cmp.getOutput(0, mOut);
    
//     out.resize(numBins);
//     for (u32 i = 0; i < numBins; ++i){
//         out[i] = mOut(i, 0) & 1;
//     }        
    
    
    
//  return;  

// }
