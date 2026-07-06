#include "separate/l_infty_separate_protocol_two.h"

using namespace oc;

void L_Infty_FPSI_separate_two(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, u64 &receiver_soprf_num)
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
        sender_rukv = sender_dIDG_with_opprf(numElements_m, numElements_n, delta, dimension, chl, input, cuckoo_item_index);
        

        u32 numBins = cuckoo_item_index.size();
        u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
        std::vector<block> ecs_input(numBins * dimension * prefixes_size);

        for (u64 i = 0; i < ecs_input.size(); i++)
        {
            ecs_input[i] = block(sender_rukv[i].mData[0], sender_rukv[i].mData[0]);
        }

        //sender act as ECS's receiver
        std::vector<u64> Rand_Su(numBins);
        receiver_ecs(ecs_input, numBins, delta, dimension, chl, Rand_Su);

        //protocol phase 7
        //first PS
        Shuffle2Party_block shuffleParty(1, numBins);
        shuffleParty.getShareCorrelation();
        std::vector<block> ps_output(numBins);
        coproto::sync_wait(shuffleParty.run(chl, ps_output));

        std::vector<u32> mPi(numBins);
        mPi = shuffleParty.mPi;

        //protocol phase 8
        //use PEQT from oprf
        std::vector<u64> Rand_Pi_Su(Rand_Su);
        permuteU64(mPi, Rand_Pi_Su);
        std::vector<block> sender_peqt_input(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
            block temp = block(0, Rand_Pi_Su[i]);
            sender_peqt_input[i] = temp - ps_output[i];
        }
        
        //peqt from oprf
        runPeqtSender(numBins, chl, sender_peqt_input);

        //peqt from ddh
        // runDdhPeqtSender(numBins, chl, sender_peqt_input);

        //get Q*
        std::vector<u64> Q_star(numBins); 
        u64 empty_bin_tip = 0xFFFFFFFFFFFFFFFF;
        
        for(u64 i = 0; i < numBins; ++i) {
            u64 raw_idx = cuckoo_item_index[i];
            
            if(raw_idx != empty_bin_tip) { 
                Q_star[i] = input[raw_idx * dimension]; 
            }
        }


        std::vector<u64> after_Pi_Q(Q_star);

        permuteU64(mPi, after_Pi_Q);

        //for protocol phase 9,10
        std::vector<block> m0_vec(numBins);
        std::vector<block> m1_vec(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
                m0_vec[i] = BLOCK_ABORT;
                m1_vec[i] = block(0, after_Pi_Q[i]);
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
        receiver_rukv = receiver_dIDG_with_opprf(numElements_m, numElements_n, delta, dimension, chl, input, simple_item_index, receiver_soprf_num);
        
        //prepare for ECS
        //compute Rand_Ru
        u32 numBins = simple_item_index.size();
        std::vector<block> Rand_Ru(numBins);

        // Protocol Step 3: Rand_u = Sum_{k} (r_{u,k})
        for (u32 i = 0; i < numBins; ++i)
        {
            block sum = oc::ZeroBlock;

            for (u32 k = 0; k < dimension; ++k)
            {
                u32 flat_idx = i * dimension + k;
                
                sum = sum + receiver_rukv[flat_idx];
            }
            Rand_Ru[i] = sum;
        }

        //receiver act as ECS's sender
        //get input
        u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
        std::vector<block> ecs_input(numBins * dimension * prefixes_size);
        for (u64 i = 0; i < numBins; i++)
        {
            for (u64 k = 0; k < dimension; k++)
            {
                u64 value = receiver_rukv[i * dimension + k].mData[0];
                for (u64  v= 0; v < prefixes_size; v++)
                {
                    u64 index = i * dimension * prefixes_size + k * prefixes_size + v;
                    ecs_input[index] = block(0, value); 
                }
            }
            
        }
        
        sender_ecs(ecs_input, numBins, delta, dimension, chl);

        //protocol phase 7
        //first PS
        Shuffle2Party_block shuffleParty(0, numBins);
        shuffleParty.getShareCorrelation();

        std::vector<block> ps_input(numBins);

        for (u64 i = 0; i < numBins; i++)
        {
            u64 temp = Rand_Ru[i].mData[0];
            ps_input[i] = block(0, temp);
        }
        

        std::vector<block> ps_output(ps_input);
        coproto::sync_wait(shuffleParty.run(chl, ps_output)); 


        //protocol phase 8
        //use PEQT from oprf
        std::vector<block> receiver_peqt_input(ps_output);
        BitVector real_choice_bit(numBins);

        //PEQT from oprf
        runPeqtReceiver(numBins, chl, receiver_peqt_input, real_choice_bit);

        //PEQT from DDH
        // runDdhPeqtReceiver(numBins, chl, receiver_peqt_input, real_choice_bit);

        //for protocol phase 10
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