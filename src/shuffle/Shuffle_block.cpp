#include "shuffle/Shuffle_block.h"
#include "common/ps_path.h"

using namespace coproto;



void permuteBlock(std::vector<u32> &pi, std::vector<block> &data){
    std::vector<block> res(data.size());
    for (size_t i = 0; i < pi.size(); ++i){
        res[i] = data[pi[i]];
    }
    data.assign(res.begin(), res.end());
}

void Shuffle2Party_block::getShareCorrelation(std::string fileName){
    std::string inFileName = log_delta_ps_path(fileName + "_" + std::to_string(mNumElements) + "_P" + std::to_string(mIdx + 1) + "_block");

    std::ifstream inFile;
    inFile.open(inFileName, std::ios::binary | std::ios::in);
    if (!inFile.is_open()){
        std::cout << "Shuffle2Party" << "\n";
        std::cout << "opening file failed" << inFileName << "\n";
        return;
    }

    
    if (mIdx == 0){
        inFile.read((char*)maprime.data(), maprime.size() * sizeof(block));
        inFile.read((char*)mb.data(), mb.size() * sizeof(block));
    }
    // read permutation for party 2

    // read a for party 2 to party k
    if (mIdx == 1){
        inFile.read((char*)mPi.data(), mPi.size() * sizeof(int));
        inFile.read((char*)ma.data(), ma.size() * sizeof(block));
        inFile.read((char*)mdelta.data(), mdelta.size() * sizeof(block));
    }

}


Proto Shuffle2Party_block::run(Socket &chl, std::vector<block> &data){

    MC_BEGIN(
        task<>, &chl, &data, this, i = u32{}, j = u32{}, 
        z = std::vector<block>{}, zprime = std::vector<block>{});

    // party{1} receive from all other parties, and send to party{2}
    // chl[i] is the channel with party{i + 2}(i = 0, 1, ..., mNumParties - 2)
    if (mIdx == 0){
        // compute zprime
        zprime.resize(mNumElements);

        for (i = 0; i < mNumElements; ++i){
            zprime[i] = data[i] - maprime[i];
        }
        // send zprime to party 2
        MC_AWAIT(chl.send(zprime));
        // output b1
        data = mb;
    }
    else {
        zprime.resize(mNumElements);
        MC_AWAIT(chl.recv(zprime));
        // compute zprime{i}
        for (i = 0; i < mNumElements; ++i){
            zprime[i] -= ma[i];
        }
        permuteBlock(mPi, zprime);
        for (i = 0; i < mNumElements; ++i){
            zprime[i] += mdelta[i];
        }
        // output zprime{k}
        data = zprime;
    }

    MC_END();
}
