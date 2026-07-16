#include "apart/l_infty_protocol_two.h"
#include "apart/l_infty_protocol_profile.h"
#include "apart/l_infty_protocol_utils.h"
#include "apart/prefix_policy.h"

using namespace oc;
namespace li_detail = log_delta::apart_l_infty;
namespace li_profile = log_delta::apart_l_infty::profile;


void L_Infty_FPSI_Two(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, std::vector<u64> &input, Socket &chl, std::vector<u64> &output)
{
    li_profile::PhaseTrace trace("li_apart_opprf_ecs_ps_peqt", idx);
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

        u32 numBins = cuckoo_item_index.size();
        std::vector<block> ecs_input;
        li_detail::fillSenderEcsInput(sender_rukv, ecs_input);
        trace.mark("ecs_input");

        //sender act as ECS's receiver
        std::vector<u64> Rand_Su(numBins);
        receiver_ecs(ecs_input, numBins, delta, dimension, chl, Rand_Su);
        trace.mark("ecs");

        //protocol phase 7
        //first PS
        Shuffle2Party_block shuffleParty(1, numBins);
        shuffleParty.getShareCorrelation();
        std::vector<block> ps_output(numBins);
        coproto::sync_wait(shuffleParty.run(chl, ps_output));

        const auto &mPi = shuffleParty.mPi;
        trace.mark("shuffle_ps");

        //protocol phase 8
        //use PEQT from oprf
        std::vector<u64> Rand_Pi_Su(Rand_Su);
        permuteU64(mPi, Rand_Pi_Su);
        std::vector<block> sender_peqt_input(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
            sender_peqt_input[i] = block(0, Rand_Pi_Su[i]) - ps_output[i];
        }
        trace.mark("peqt_input");
        
        //peqt from oprf
        runPeqtSender(numBins, chl, sender_peqt_input);
        trace.mark("peqt");

        //get Q*
        std::vector<u64> Q_star;
        li_detail::fillQStar(cuckoo_item_index, input, dimension, Q_star);


        std::vector<u64> after_Pi_Q(Q_star);

        permuteU64(mPi, after_Pi_Q);

        //for protocol phase 9,10
        std::vector<block> m0_vec;
        std::vector<block> m1_vec;
        li_detail::fillDirectFinalOtMessages(after_Pi_Q, BLOCK_ABORT, m0_vec, m1_vec);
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
        
        //prepare for ECS
        //compute Rand_Ru
        u32 numBins = static_cast<u32>(receiver_rukv.size() / dimension);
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
        u32 prefixes_size = log_delta::apart_prefix::liPrefixSize(delta);
        std::vector<block> ecs_input;
        li_detail::fillReceiverEcsInput(receiver_rukv, numBins, dimension, prefixes_size, ecs_input);
        trace.mark("ecs_input");
        
        sender_ecs(ecs_input, numBins, delta, dimension, chl);
        trace.mark("ecs");

        //protocol phase 7
        //first PS
        Shuffle2Party_block shuffleParty(0, numBins);
        shuffleParty.getShareCorrelation();

        std::vector<block> ps_input(numBins);
        for (u64 i = 0; i < numBins; i++)
        {
            ps_input[i] = block(0, Rand_Ru[i].mData[0]);
        }
        

        std::vector<block> ps_output(ps_input);
        coproto::sync_wait(shuffleParty.run(chl, ps_output)); 
        trace.mark("shuffle_ps");


        //protocol phase 8
        //use PEQT from oprf
        std::vector<block> receiver_peqt_input(ps_output);
        BitVector real_choice_bit(numBins);
        trace.mark("peqt_input");

        //PEQT from oprf
        runPeqtReceiver(numBins, chl, receiver_peqt_input, real_choice_bit);
        trace.mark("peqt");

        //for protocol phase 10
        u64 numOTs = numBins;
        std::vector<block> output_block(numOTs);
        runSilentOTReceiver(numOTs, chl, real_choice_bit, output_block);
        li_detail::copyBlockLow64ToOutput(output_block, output);
        trace.mark("final_ot");
        trace.print();
        
        
    }
    
}
