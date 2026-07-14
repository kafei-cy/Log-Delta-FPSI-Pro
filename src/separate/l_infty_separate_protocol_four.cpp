#include "separate/l_infty_separate_protocol_four.h"

using namespace oc;

void L_Infty_FPSI_separate_four(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, u64 &receiver_soprf_num, simulate_soprf::Stats *soprf_stats, simulate_ecss::Stats *ecss_stats)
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
        //prepare for ECSS
        u32 numBins = cuckoo_item_index.size();
        u32 prefixes_size = prefix_sparse_size(delta);
        std::vector<block> ecss_input(numBins * dimension * prefixes_size);

        //sender as ecss's receiver
        for (u64 i = 0; i < ecss_input.size(); i++)
        {
            ecss_input[i] = block(sender_rukv[i].mData[0], sender_rukv[i].mData[0]);
        }

        std::vector<u64> Rand_Su(numBins);
        receiver_ecss(ecss_input, numBins, delta, dimension, chl, Rand_Su);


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
        //prepare for ECSS
        u32 numBins = dIDGNumBins(numElements_m);
        u32 prefixes_size = prefix_sparse_size(delta);
        std::vector<block> ecss_input(numBins * dimension * prefixes_size);

        for (u64 i = 0; i < ecss_input.size(); i++)
        {
            u64 block_one = 0 - receiver_rukv[i].mData[0];
            ecss_input[i] = block(block_one, receiver_rukv[i].mData[0]);
        }

        std::vector<u64> Rand_Ru(numBins);
        sender_ecss(ecss_input, numBins, delta, dimension, chl, Rand_Ru);     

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
