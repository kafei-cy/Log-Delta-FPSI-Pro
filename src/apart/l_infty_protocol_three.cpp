#include "apart/l_infty_protocol_three.h"
#include "apart/l_infty_protocol_profile.h"
#include "apart/l_infty_protocol_utils.h"
#include "apart/prefix_policy.h"
#include "circuit/circuit.h"

using namespace oc;
namespace li_detail = log_delta::apart_l_infty;
namespace li_profile = log_delta::apart_l_infty::profile;


void L_Infty_FPSI_Three(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output)
{
    li_profile::PhaseTrace trace("li_apart_opprf_and", idx);
    PRNG prng(sysRandomSeed());
    u32 numBins;
    u32 max_bin_size;
    BitVector ssPIT_output;
    BitVector BV_bu0;
    BitVector BV_bu1;

    block BLOCK_DUMMY = block(12345678, 23456789);
    block BLOCK_ABORT = block(23456789, 12345678);
    const bool use_sparse_prefix = log_delta::apart_prefix::useSparsePrefix();

    //idx = 0 as sender
    if (idx == 0)
    {   
        oc::CuckooIndex cuckoo;
        std::vector<u64> cuckoo_item_index;
        std::vector<block> sender_rukv;
        //do spatial hash and generate Sender's input for opprf (Sender as the receiver in opprf)
        // protocol phase 1 - 5 
        sender_rukv = sender_spatial_hash_with_opprf(numElements_m, numElements_n, delta, dimension, chl, input, cuckoo_item_index, use_sparse_prefix);
        trace.mark("spatial_hash_opprf");

        //prepare for ssPEQT
        u32 numBins = cuckoo_item_index.size();
        u32 prefixes_size = log_delta::apart_prefix::liPrefixSize(delta);

        u64 ssPEQT_size = numBins * dimension * prefixes_size;
        u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_size);
        u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
        mMatrix<u8> ssPEQT_input(ssPEQT_size, keyByteLength, AllocType::Uninitialized);
        //for ssPEQT, must use Matrix
        for (u64 i = 0; i < ssPEQT_size; i++)
        {
            setSSPEQTMatrixRow(ssPEQT_input, i, sender_rukv[i].mData[0], keyByteLength);
        }
        trace.mark("sspeqt_input");

        BitVector ssPEQT_output;
        ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
        trace.mark("sspeqt");

        //secure and
        //secure and's input must be Matrix
        BitVector sec_and_set(dimension);
        u32 dimension_byte_len = sec_and_set.sizeBytes();
        u32 sAND_input_size = numBins;
        mMatrix<u8> sAND_input(sAND_input_size, dimension_byte_len, AllocType::Uninitialized);
        li_detail::fillAndInputFromPeqt(ssPEQT_output, numBins, dimension, prefixes_size, dimension_byte_len, sAND_input);
        trace.mark("and_input");

        BitVector sAND_output(numBins);
        mfiANDsend(dimension, sAND_input, sAND_output, chl);
        trace.mark("secure_and");

        //use our secure and
        // BitVector sAND_input(numBins * dimension);
        // for (u64 i = 0; i < numBins; i++)
        // {
        //     for (u64 j = 0; j < dimension; j++)
        //     {
        //         u8 temp = 0;
        //         for (u64 p = 0; p < prefixes_size; p++)
        //         {
        //             u64 index = i * dimension * prefixes_size + j * prefixes_size + p;
        //             temp ^= ssPEQT_output[index];
        //         }
        //         u64 AND_idx = i * dimension + j;
        //         sAND_input[AND_idx] = temp;
        //     }
        // }
        
        // BitVector sAND_output(numBins);
        // runSecureAndSender(dimension, numBins, chl, sAND_input, sAND_output);


        //for protocol phase 8,9,10
        std::vector<u8> before_Pi_vec;
        li_detail::bitVectorToU8(sAND_output, numBins, before_Pi_vec);
        std::vector<u8> ps_output(before_Pi_vec);

        Shuffle2Party_u8 shuffleParty(1, numBins);

        shuffleParty.getShareCorrelation();
        //run permute + shuffle with PI
        coproto::sync_wait(shuffleParty.run(chl, ps_output));

        for (u32 i = 0; i < numBins; i++)
        {
            ps_output[i] = ps_output[i] & 1;
        }
        
        const auto &mPi = shuffleParty.mPi;

        std::vector<u8> after_Pi_vec(before_Pi_vec);
        permuteU8(mPi, after_Pi_vec);

        
        std::vector<u64> Q_star;
        li_detail::fillQStar(cuckoo_item_index, input, dimension, Q_star);


        std::vector<u64> after_Pi_Q(Q_star);

        permuteU64(mPi, after_Pi_Q);
        trace.mark("shuffle_ps");

        //for protocol phase 9,10
        std::vector<block> m0_vec;
        std::vector<block> m1_vec;
        li_detail::fillSwappedFinalOtMessages(after_Pi_vec, ps_output, after_Pi_Q, BLOCK_ABORT, m0_vec, m1_vec);
        trace.mark("final_ot_input");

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
        // protocol phase 1 - 5 
        receiver_rukv = receiver_spatial_hash_with_opprf(numElements_m, numElements_n, delta, dimension, chl, input, simple_item_index, use_sparse_prefix, false);
        trace.mark("spatial_hash_opprf");
        
        //prepare for ssPEQT
        u32 numBins = static_cast<u32>(receiver_rukv.size() / dimension);
        u32 prefixes_size = log_delta::apart_prefix::liPrefixSize(delta);

        u64 ssPEQT_size = numBins * dimension * prefixes_size;
        u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_size);
        u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
        mMatrix<u8> ssPEQT_input(ssPEQT_size, keyByteLength, AllocType::Uninitialized);
        for (u64 i = 0; i < ssPEQT_size; i++)
        {
            u64 index = i/prefixes_size;
            setSSPEQTMatrixRow(ssPEQT_input, i, receiver_rukv[index].mData[0], keyByteLength);
        }
        trace.mark("sspeqt_input");

        BitVector ssPEQT_output;
        ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
        trace.mark("sspeqt");

        //secure and
        //secure and's input must be Matrix
        BitVector sec_and_set(dimension);
        u32 dimension_byte_len = sec_and_set.sizeBytes();
        u32 sAND_input_size = numBins;
        mMatrix<u8> sAND_input(sAND_input_size, dimension_byte_len, AllocType::Uninitialized);
        li_detail::fillAndInputFromPeqt(ssPEQT_output, numBins, dimension, prefixes_size, dimension_byte_len, sAND_input);
        trace.mark("and_input");

        BitVector sAND_output(numBins);
        mfiANDrecv(dimension, sAND_input, sAND_output, chl);
        trace.mark("secure_and");

        //use our secure and
        // BitVector sAND_input(numBins * dimension);
        // for (u64 i = 0; i < numBins; i++)
        // {
        //     for (u64 j = 0; j < dimension; j++)
        //     {
        //         u8 temp = 0;
        //         for (u64 p = 0; p < prefixes_size; p++)
        //         {
        //             u64 index = i * dimension * prefixes_size + j * prefixes_size + p;
        //             temp ^= ssPEQT_output[index];
        //         }
        //         u64 AND_idx = i * dimension + j;
        //         sAND_input[AND_idx] = temp;
        //     }
        // }
        
        // BitVector sAND_output(numBins);
        // runSecureAndReceiver(dimension, numBins, chl, sAND_input, sAND_output);


        //for protocol phase 8
        //bit change to u8
        std::vector<u8> ps_input;
        li_detail::bitVectorToU8(sAND_output, numBins, ps_input);

        // permute + shuffle vecSlabel: input data
        Shuffle2Party_u8 shuffleParty(0, numBins);
        shuffleParty.getShareCorrelation();

        std::vector<u8> ps_output(ps_input);
        coproto::sync_wait(shuffleParty.run(chl, ps_output));  

        BitVector real_choice_bit;
        li_detail::shuffledU8ToChoiceBits(ps_output, real_choice_bit);
        trace.mark("shuffle_ps");

        //for protocol phase 10
        u64 numOTs = numBins;
        std::vector<block> output_block(numOTs);
        runSilentOTReceiver(numOTs, chl, real_choice_bit, output_block);
        li_detail::copyBlockLow64ToOutput(output_block, output);
        trace.mark("final_ot");
        trace.print();

        
        
    }
    
}
