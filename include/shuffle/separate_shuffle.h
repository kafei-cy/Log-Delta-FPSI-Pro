#pragma once

#include "common/define.h"
#include "common/global.h"

void permuteU32(const std::vector<u32> &pi, std::vector<u32> &data);

void permute(const std::vector<u32> &pi, std::vector<block> &data);


class Shuffle2Party{
public:
    Shuffle2Party(u32 idx, u32 numElements){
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
    ~Shuffle2Party() = default;

    // get share correlation
    void getShareCorrelation(u32 maxElementInFile = 0, std::string fileName = "sc_fpsi");

    // run 2 party shuffle protocol
    // @param chl: channels with all other parties
    Proto run(coproto::Socket &chl, std::vector<block> &data);
    // Proto run_u64(coproto::Socket &chl, std::vector<u64> &data);

    u32 mIdx, mNumElements;
    std::vector<block> ma, maprime, mb, mdelta;
    std::vector<u32> mPi;
};

