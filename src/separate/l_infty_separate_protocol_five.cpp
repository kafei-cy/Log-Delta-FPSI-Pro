#include "separate/l_infty_separate_protocol_four.h"

using namespace oc;

void L_Infty_FPSI_separate_five(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, u64 &receiver_soprf_num, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats)
{
    PRNG prng(sysRandomSeed());
    u32 numBins;
    u32 max_bin_size;
    BitVector ssPIT_output;
    BitVector BV_bu0;
    BitVector BV_bu1;

    block BLOCK_DUMMY = block(12345678, 23456789);
    block BLOCK_ABORT = block(23456789, 12345678);

    //idx = 0 as sender
    if (idx == 0)
    {   
        oc::CuckooIndex cuckoo;
        std::vector<u64> cuckoo_item_index;
        std::vector<block> sender_rukv;
        //do dIDG and generate Sender's input for opprf (Sender as the receiver in opprf)
        // protocol phase 1 - 6
        sender_rukv = sender_dIDG_with_soprf(numElements_m, numElements_n, delta, dimension, chl, input, cuckoo_item_index, true, soprf_stats, ecss_stats);
        
        //for protocol phase 7
        //prepare for ssPEQT
        u32 numBins = cuckoo_item_index.size();
        u32 prefixes_size = prefix_sparse_size(delta);

        u64 ssPEQT_size = numBins * dimension * prefixes_size;
        u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_size);
        u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
        mMatrix<u8> ssPEQT_input(ssPEQT_size, keyByteLength, AllocType::Uninitialized);
        //for ssPEQT, must use Matrix
        for (u64 i = 0; i < ssPEQT_size; i++)
        {
            u64 temp = sender_rukv[i].mData[0];
            setSSPEQTMatrixRow(ssPEQT_input, i, temp, keyByteLength);
        }

        BitVector ssPEQT_output;
        ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

        //for protocol phase 8
        //secure and
        //secure and's input must be Matrix
        BitVector sec_and_set(dimension);
        u32 dimension_byte_len = sec_and_set.sizeBytes();
        u32 sAND_input_size = numBins;
        mMatrix<u8> sAND_input(sAND_input_size , dimension_byte_len);

        for (u64 i = 0; i < numBins; i++)
        {
            BitVector b_Suk(dimension);
            for (u64 j = 0; j < dimension; j++)
            {
                for (u64 p = 0; p < prefixes_size; p++)
                {
                    u64 index = i * dimension * prefixes_size + j * prefixes_size + p;
                    b_Suk[j] ^= ssPEQT_output[index];
                }
            }
            memcpy(&sAND_input(i, 0), b_Suk.data(), dimension_byte_len);
        }

        BitVector sAND_output(numBins);
        mfiANDsend(dimension, sAND_input, sAND_output, chl);

        //for protocol phase 9
        std::vector<u64> Q_star(numBins); 
        u64 empty_bin_tip = 0xFFFFFFFFFFFFFFFF;
        //problem
        for(u64 i = 0; i < numBins; ++i) {
            u64 raw_idx = cuckoo_item_index[i];
            
            if(raw_idx != empty_bin_tip) { 
                Q_star[i] = input[raw_idx * dimension]; 
            }
        }

        std::vector<block> m0_vec(numBins);
        std::vector<block> m1_vec(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
            u64 swap_or_not = sAND_output[i];
            if (swap_or_not == 0)
            {
                m0_vec[i] = BLOCK_ABORT;
                m1_vec[i] = block(0, Q_star[i]);
            }else if (swap_or_not == 1){
                m0_vec[i] = block(0, Q_star[i]);
                m1_vec[i] = BLOCK_ABORT;
            }
            
        }

        u64 numOTs = numBins;
        runSilentOTSender(numOTs, chl, m0_vec, m1_vec);

        
    }
    else if(idx == 1)
    {
        std::vector<std::vector<u64>> simple_item_index;
        std::vector<block> receiver_rukv;
        //do spatial hash and generate Receiver's input for opprf (Receiver as the Sender in opprf)
        // protocol phase 1 - 5 
        receiver_soprf_num = 0;
        receiver_rukv = receiver_dIDG_with_soprf(numElements_m, numElements_n, delta, dimension, chl, input, simple_item_index, receiver_soprf_num, false, true, soprf_stats, ecss_stats);
        
        //for protocol phase 7
        //prepare for secure and
        u32 numBins = dIDGNumBins(numElements_m);
        u32 prefixes_size = prefix_sparse_size(delta);

        u64 ssPEQT_size = numBins * dimension * prefixes_size;
        u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_size);
        u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
        mMatrix<u8> ssPEQT_input(ssPEQT_size, keyByteLength, AllocType::Uninitialized);
        for (u64 i = 0; i < ssPEQT_size; i++)
        {
            u64 temp = receiver_rukv[i].mData[0];
            setSSPEQTMatrixRow(ssPEQT_input, i, temp, keyByteLength);
        }

        BitVector ssPEQT_output;
        ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

        //for protocol phase 8
        //secure and
        //secure and's input must be Matrix
        BitVector sec_and_set(dimension);
        u32 dimension_byte_len = sec_and_set.sizeBytes();
        u32 sAND_input_size = numBins;
        mMatrix<u8> sAND_input(sAND_input_size , dimension_byte_len);

        for (u64 i = 0; i < numBins; i++)
        {
            BitVector b_Ruk(dimension);
            for (u64 j = 0; j < dimension; j++)
            {
                for (u64 p = 0; p < prefixes_size; p++)
                {
                    u64 index = i * dimension * prefixes_size + j * prefixes_size + p;
                    b_Ruk[j] ^= ssPEQT_output[index];
                }
                
            }
            memcpy(&sAND_input(i, 0), b_Ruk.data(), dimension_byte_len);
            
        }

        BitVector sAND_output(numBins);
        mfiANDrecv(dimension, sAND_input, sAND_output, chl);

        BitVector real_choice_bit(sAND_output);
        //for protocol phase 9
        u64 numOTs = numBins;
        output.resize(numOTs);
        std::vector<block> output_block(numOTs);
        runSilentOTReceiver(numOTs, chl, real_choice_bit, output_block);
        for (u64 i = 0; i < numOTs; i++)
        {
            output[i] = output_block[i].mData[0];
        }
        
    }
    
}
