#include "shuffle/separate_shuffle.h"
#include "common/ps_path.h"

#include <stdexcept>

using namespace coproto;


void permuteU32(const std::vector<u32> &pi, std::vector<u32> &data){
    std::vector<u32> res(data.size());
    for (size_t i = 0; i < pi.size(); ++i){
        res[i] = data[pi[i]];
    }
    data.swap(res);
}


void permute(const std::vector<u32> &pi, std::vector<block> &data){
    std::vector<block> res(data.size());
    for (size_t i = 0; i < pi.size(); ++i){
        res[i] = data[pi[i]];
    }
    data.swap(res);
}


void Shuffle2Party::getShareCorrelation(u32 maxElementInFile, std::string fileName){

    u32 targetSize = (maxElementInFile > 0) ? maxElementInFile : mNumElements;

    std::string inFileName = log_delta_ps_path(fileName + "_" + std::to_string(targetSize) + "_P" + std::to_string(mIdx + 1));

    std::ifstream inFile;
    inFile.open(inFileName, std::ios::binary | std::ios::in);
    if (!inFile.is_open()){
        throw std::runtime_error("Shuffle2Party opening file failed: " + inFileName);
    }

    if (targetSize >= mNumElements)
    {
        if (mIdx == 0){
            inFile.read((char*)maprime.data(), mNumElements * sizeof(block));

            //skip the maprime we not need
            u64 skip_blocks = targetSize - mNumElements;
            inFile.seekg(skip_blocks * sizeof(block), std::ios::cur);

            inFile.read((char*)mb.data(), mNumElements * sizeof(block));
        }
        // read permutation for party 2

        // read a for party 2 to party k
        if (mIdx == 1){
            u64 skip_count = targetSize - mNumElements;
            inFile.read((char*)mPi.data(), mNumElements * sizeof(int));
            for (u32 i = 0; i < mNumElements; ++i) {
                if (mPi[i] >= mNumElements) {
                    throw std::runtime_error("Shuffle2Party permutation exceeds requested element count; regenerate PS correlation for this exact size");
                }
            }
            inFile.seekg(skip_count * sizeof(u32), std::ios::cur);

            inFile.read((char*)ma.data(), mNumElements * sizeof(block));
            inFile.seekg(skip_count * sizeof(block), std::ios::cur);

            inFile.read((char*)mdelta.data(), mNumElements * sizeof(block));
        }

        inFile.close();
    }else{
        u64 smallSize = targetSize;
        std::vector<u32> small_mPi;
        std::vector<block> small_ma, small_mdelta, small_maprime, small_mb;

        if (mIdx == 0) {
            small_maprime.resize(smallSize);
            small_mb.resize(smallSize);
            inFile.read((char*)small_maprime.data(), smallSize * sizeof(block));
            inFile.read((char*)small_mb.data(), smallSize * sizeof(block));
        } else if (mIdx == 1) {
            small_mPi.resize(smallSize);
            small_ma.resize(smallSize);
            small_mdelta.resize(smallSize);
            inFile.read((char*)small_mPi.data(), smallSize * sizeof(u32));
            inFile.read((char*)small_ma.data(), smallSize * sizeof(block));
            inFile.read((char*)small_mdelta.data(), smallSize * sizeof(block));
        }
        inFile.close();

        if (mIdx == 0) {
            this->maprime.resize(mNumElements);
            this->mb.resize(mNumElements);
        } else if (mIdx == 1) {
            this->mPi.resize(mNumElements);
            this->ma.resize(mNumElements);
            this->mdelta.resize(mNumElements);
        }

        for (u32 i = 0; i < mNumElements; ++i) {
            u32 idx = i % smallSize; 
            
            u32 block_offset = (i / smallSize) * smallSize;

            if (mIdx == 0) {
                this->maprime[i] = small_maprime[idx];
                this->mb[i]      = small_mb[idx];
            } else if (mIdx == 1) {
                this->ma[i]     = small_ma[idx];
                this->mdelta[i] = small_mdelta[idx];
                this->mPi[i]    = small_mPi[idx] + block_offset;
            }
        }
    }
    
    


}

Proto Shuffle2Party::run(Socket &chl, std::vector<block> &data){

    MC_BEGIN(
        task<>, &chl, &data, this, i = u32{}, j = u32{}, 
        z = std::vector<block>{}, zprime = std::vector<block>{});

    // party{1} receive from all other parties, and send to party{2}
    // chl[i] is the channel with party{i + 2}(i = 0, 1, ..., mNumParties - 2)

    //mIdx == 0, input data
    //mIdx == 1, input empty vector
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
        permute(mPi, zprime);
        for (i = 0; i < mNumElements; ++i){
            zprime[i] += mdelta[i];
        }
        // output zprime{k}
        data = zprime;
    }

    MC_END();
}
