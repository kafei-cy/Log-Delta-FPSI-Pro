#include "apart/l_infty_protocol_four.h"
#include "apart/l_infty_protocol_profile.h"
#include "apart/prefix_policy.h"

using namespace oc;
namespace li_profile = log_delta::apart_l_infty::profile;

void L_Infty_FPSI_Four(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, simulate_soprf::Stats *soprf_stats)
{
    li_profile::PhaseTrace trace("li_apart_soprf_ecss", idx);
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
        //prepare for ECSS
        u32 numBins = cuckoo_item_index.size();
        if (sender_rukv.size() != static_cast<u64>(numBins) * dimension * prefixes_size) {
            throw std::runtime_error("invalid sOPRF sender output size");
        }
        std::vector<block> ecss_input(numBins * dimension * prefixes_size);

        //sender as ecss's receiver
        for (u64 i = 0; i < ecss_input.size(); i++)
        {
            ecss_input[i] = block(sender_rukv[i].mData[0], sender_rukv[i].mData[0]);
        }

        std::vector<u64> Rand_Su(numBins);
        receiver_ecss(ecss_input, numBins, delta, dimension, chl, Rand_Su);
        trace.mark("ecss");


        //for protocol phase 8
        //run PEQT
        std::vector<block> sender_peqt_input(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
            u64 temp = 0 - Rand_Su[i];
            sender_peqt_input[i] = block(0, temp);
        }
        
        //peqt from oprf
        runPeqtSender(numBins, chl, sender_peqt_input);
        trace.mark("peqt");

        //for protocol phase 9
        //get Q*
        std::vector<u64> Q_star(numBins); 
        u64 empty_bin_tip = 0xFFFFFFFFFFFFFFFF;
        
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
                m0_vec[i] = BLOCK_ABORT;
                m1_vec[i] = block(0, Q_star[i]);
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
        //prepare for ECSS
        u32 numBins = static_cast<u32>(receiver_rukv.size() / (static_cast<u64>(dimension) * prefixes_size));
        if (receiver_rukv.size() != static_cast<u64>(numBins) * dimension * prefixes_size) {
            throw std::runtime_error("invalid sOPRF receiver output size");
        }
        std::vector<block> ecss_input(numBins * dimension * prefixes_size);

        for (u64 i = 0; i < ecss_input.size(); i++)
        {
            u64 block_one = 0 - receiver_rukv[i].mData[0];
            ecss_input[i] = block(block_one, receiver_rukv[i].mData[0]);
        }

        std::vector<u64> Rand_Ru(numBins);
        sender_ecss(ecss_input, numBins, delta, dimension, chl, Rand_Ru);     
        trace.mark("ecss");

        //for protocol phase 8
        //run PEQT
        std::vector<block> receiver_peqt_input(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
            u64 temp = Rand_Ru[i];
            receiver_peqt_input[i] = block(0, temp);
        }
        BitVector real_choice_bit(numBins);

        //PEQT from oprf
        runPeqtReceiver(numBins, chl, receiver_peqt_input, real_choice_bit);
        trace.mark("peqt");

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
