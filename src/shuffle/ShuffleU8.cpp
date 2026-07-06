#include "shuffle/ShuffleU8.h"
#include "common/ps_path.h"

using namespace coproto;

void permuteU8(std::vector<u32> &pi, std::vector<u8> &data){
    std::vector<u8> res(data.size());
    for (size_t i = 0; i < pi.size(); ++i){
        res[i] = data[pi[i]];
    }
    data.assign(res.begin(), res.end());
}

void permuteU64(std::vector<u32> &pi, std::vector<u64> &data){
    std::vector<u64> res(data.size());
    for (size_t i = 0; i < pi.size(); ++i){
        res[i] = data[pi[i]];
    }
    data.assign(res.begin(), res.end());
}

void Shuffle2Party_u8::getShareCorrelation(std::string fileName){
    std::string inFileName = log_delta_ps_path(fileName + "_" + std::to_string(mNumElements) + "_P" + std::to_string(mIdx + 1) + "_u8");

    std::ifstream inFile;
    inFile.open(inFileName, std::ios::binary | std::ios::in);
    if (!inFile.is_open()){
        std::cout << "Shuffle2Party_u8" << "\n";
        std::cout << "opening file failed" << inFileName << "\n";
        return;
    }

    
    if (mIdx == 0){
        inFile.read((char*)maprime.data(), maprime.size() * sizeof(maprime[0]));
        inFile.read((char*)mb.data(), mb.size() * sizeof(mb[0]));
    }
    // read permutation for party 2

    // read a for party 2 to party k
    if (mIdx == 1){
        inFile.read((char*)mPi.data(), mPi.size() * sizeof(mPi[0]));
        inFile.read((char*)ma.data(), ma.size() * sizeof(ma[0]));
        inFile.read((char*)mdelta.data(), mdelta.size() * sizeof(mdelta[0]));
    }

}


Proto Shuffle2Party_u8::run(Socket &chl, std::vector<u8> &data){

    MC_BEGIN(
        task<>, &chl, &data, this, i = u32{}, j = u32{}, 
        z = std::vector<u8>{}, zprime = std::vector<u8>{});

    // party{1} receive from all other parties, and send to party{2}
    // chl[i] is the channel with party{i + 2}(i = 0, 1, ..., mNumParties - 2)
    if (mIdx == 0){
        // compute zprime
        zprime.resize(mNumElements);

        for (i = 0; i < mNumElements; ++i){
            // zprime[i] = data[i] - maprime[i];
            zprime[i] = data[i] ^ maprime[i];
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
            // zprime[i] -= ma[i];
            zprime[i] ^= ma[i];
        }
        permuteU8(mPi, zprime);
        for (i = 0; i < mNumElements; ++i){
            // zprime[i] += mdelta[i];
            zprime[i] ^= mdelta[i];
        }
        // output zprime{k}
        data = zprime;
    }

    MC_END();
}
