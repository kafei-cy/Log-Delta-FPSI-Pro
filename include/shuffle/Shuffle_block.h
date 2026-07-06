#pragma once

#include "common/define.h"
#include "common/global.h"

void permuteBlock(const std::vector<u32> &pi, std::vector<block> &data);

class Shuffle2Party_block{
public:
    Shuffle2Party_block(u32 idx, u32 numElements){
        mIdx = idx;
        mNumElements = numElements;
        if (idx == 0){
            maprime.resize(numElements);
            mb.resize(numElements);
        } else if (idx == 1){
            ma.resize(numElements);
            mdelta.resize(numElements);
            mPi.resize(numElements);
        }
        if(idx > 1 || idx < 0){
            //std::cout << "  Wrong use of Shuffle2Party" << std::endl;
        }
    }
    ~Shuffle2Party_block() = default;

    // get share correlation
    void getShareCorrelation(std::string fileName = "sc_fpsi");

    // run 2 party shuffle protocol
    // @param chl: channels with all other parties
    Proto run(coproto::Socket &chl, std::vector<block> &data);
    // Proto run_u64(coproto::Socket &chl, std::vector<u64> &data);

    u32 mIdx, mNumElements;
    std::vector<block> ma, maprime, mb, mdelta;
    std::vector<u32> mPi;
};

