#include "apart/l_infty_protocol_five.h"
#include "apart/l_infty_protocol_profile.h"
#include "apart/prefix_policy.h"

using namespace oc;
namespace li_profile = log_delta::apart_l_infty::profile;

void L_Infty_FPSI_Five(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, simulate_soprf::Stats *soprf_stats)
{
    li_profile::PhaseTrace trace("li_apart_soprf_and", idx);
    PRNG prng(sysRandomSeed());
    u32 numBins;
    u32 max_bin_size;
    BitVector ssPIT_output;
    BitVector BV_bu0;
    BitVector BV_bu1;

    block BLOCK_DUMMY = block(12345678, 23456789);
    block BLOCK_ABORT = block(23456789, 12345678);
    const bool use_sparse_prefix = log_delta::apart_prefix::useSparsePrefix();
    const u32 prefixes_size = log_delta::apart_prefix::liPrefixSize(delta);

    //idx = 0 as sender
    if (idx == 0)
    {   
        oc::CuckooIndex cuckoo;
        std::vector<u64> cuckoo_item_index;
        std::vector<block> sender_rukv;
        //do spatial hash and generate Sender's input for opprf (Sender as the receiver in opprf)
        // protocol phase 1 - 6
        sender_rukv = sender_spatial_hash_with_soprf(numElements_m, numElements_n, delta, dimension, chl, input, cuckoo_item_index, soprf_stats, use_sparse_prefix);
        trace.mark("spatial_hash_soprf");

        //for protocol phase 7
        //prepare for ssPEQT
        u32 numBins = cuckoo_item_index.size();
        if (sender_rukv.size() != static_cast<u64>(numBins) * dimension * prefixes_size) {
            throw std::runtime_error("invalid sOPRF sender output size");
        }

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
        trace.mark("sspeqt_input");

        BitVector ssPEQT_output;
        ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
        trace.mark("sspeqt");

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
        trace.mark("secure_and");

        //for protocol phase 9
        std::vector<u64> Q_star(numBins); 
        u64 empty_bin_tip = 0xFFFFFFFFFFFFFFFF;
        // The final OT payload reveals the sender's first coordinate for matched bins.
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
        trace.mark("final_ot");
        trace.print();



        
    }
    else if(idx == 1)
    {
        std::vector<std::vector<u64>> simple_item_index;
        std::vector<block> receiver_rukv;
        //do spatial hash and generate Receiver's input for opprf (Receiver as the Sender in opprf)
        // protocol phase 1 - 6 
        receiver_rukv = receiver_spatial_hash_with_soprf(numElements_m, numElements_n, delta, dimension, chl, input, simple_item_index, soprf_stats, false, use_sparse_prefix);
        trace.mark("spatial_hash_soprf");
        
        //for protocol phase 7
        //prepare for secure and
        u32 numBins = static_cast<u32>(receiver_rukv.size() / (static_cast<u64>(dimension) * prefixes_size));
        if (receiver_rukv.size() != static_cast<u64>(numBins) * dimension * prefixes_size) {
            throw std::runtime_error("invalid sOPRF receiver output size");
        }

        u64 ssPEQT_size = numBins * dimension * prefixes_size;
        u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_size);
        u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
        mMatrix<u8> ssPEQT_input(ssPEQT_size, keyByteLength, AllocType::Uninitialized);
        for (u64 i = 0; i < ssPEQT_size; i++)
        {
            u64 temp = receiver_rukv[i].mData[0];
            setSSPEQTMatrixRow(ssPEQT_input, i, temp, keyByteLength);
        }
        trace.mark("sspeqt_input");

        BitVector ssPEQT_output;
        ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
        trace.mark("sspeqt");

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
        trace.mark("secure_and");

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
        trace.mark("final_ot");
        trace.print();

        
    }
    
}
