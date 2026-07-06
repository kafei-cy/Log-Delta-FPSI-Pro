#pragma once

#include "common/define.h"
#include "common/global.h"


void permuteU8(const std::vector<u32> &pi, std::vector<u8> &data);

void permuteU64(const std::vector<u32> &pi, std::vector<u64> &data);

class Shuffle2Party_u8{
public:
    Shuffle2Party_u8(u32 idx, u32 numElements){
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
    ~Shuffle2Party_u8() = default;

    // get share correlation

    void getShareCorrelation(std::string fileName = "sc_ps");

    // run 2 party shuffle protocol
    // @param chl: channels with all other parties
    // Proto run_u64(coproto::Socket &chl, std::vector<u64> &data);
    Proto run(coproto::Socket &chl, std::vector<u8> &data);

    u32 mIdx, mNumElements;
    std::vector<u8> ma, maprime, mb, mdelta;
    std::vector<u32> mPi;
};
