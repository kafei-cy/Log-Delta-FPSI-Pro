#include "separate/l_p_separate_protocol_one.h"

using namespace oc;


void L_P_FPSI_separate(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, u32 p_norm, std::vector<u64> &input, Socket &chl, std::vector<u64> &output, u64 &receiver_soprf_num)
{
    PRNG prng(sysRandomSeed());
    u32 numBins;
    u32 max_bin_size;
    BitVector ssPIT_output;
    BitVector BV_bu0;
    BitVector BV_bu1;

    block BLOCK_DUMMY = block(12345678, 23456789);
    block BLOCK_ABORT = block(23456789, 12345678);
    u64 empty_bin_tip = 0xFFFFFFFFFFFFFFFF;

    //idx = 0 as sender
    if (idx == 0)
    {   
        oc::CuckooIndex cuckoo;
        std::vector<u64> cuckoo_item_index;
        std::vector<block> sender_rukv;
        //do spatial hash and generate Sender's input for opprf (Sender as the receiver in opprf)
        // protocol phase 1 - 4
        //this rukv is r_u,sigma,k,v,h
        sender_rukv = sender_dIDG_with_opprf_lp(numElements_m, numElements_n, delta, dimension, p_norm, chl, input, cuckoo_item_index);

        u32 numBins = cuckoo_item_index.size();
        //use delta/2
        u32 prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;

        // protocol phase 5-6
        u64 b_size = numBins * 2 * dimension * prefixes_size;
        u32 num_components = p_norm + 1;
        std::vector<std::vector<u64>> b0(b_size);
        std::vector<std::vector<u64>> b1(b_size);
        std::vector<u64> b2(b_size);

        u64 row_idx = 0; 

        for (u32 i = 0; i < numBins; ++i) 
        {
            u64 index = cuckoo_item_index[i];
            bool is_empty_bin = (index == empty_bin_tip);
            
            for (u32 sigma = 0; sigma < 2; ++sigma) 
            {
                for (u32 k = 0; k < dimension; ++k) 
                {
                    std::vector<block> prefixes;
                    u64 Q_item = 0;
                    
                    if (!is_empty_bin) {
                        Q_item = input[index * dimension + k];
                        u32 temp_prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;
                        prefix_path_plus(Q_item, temp_prefixes_size, prefixes);
                        // prefix_path(Q_item, delta / 2, prefixes); 
                    } 
                    
                    u64 vec_block_idx = (i * 2 * dimension + sigma * dimension + k); 
                    u64 r_ptr_base = vec_block_idx * prefixes_size * num_components;

                    for (u32 v = 0; v < prefixes_size; ++v) 
                    {
                        b0[row_idx].resize(num_components);
                        b1[row_idx].resize(num_components);

                        // for empty bin
                        // for protocol step 6
                        if (is_empty_bin || v >= prefixes.size()) 
                        {
                            for(auto &val : b0[row_idx]) val = prng.get<u64>();
                            for(auto &val : b1[row_idx]) val = prng.get<u64>();
                            b2[row_idx] = prng.get<u64>();
                        } else {
                            // for protocol step 5

                            // compute Bound 和 Distance
                            block prefix_blk = prefixes[v];
                            u64 p_val = prefix_blk.mData[1]; // Value
                            u64 p_shift = prefix_blk.mData[0]; // Shift
                            
                            u64 bound_val = p_val << p_shift;
                            if (sigma == 0) { // Bound(0, x): upper
                                u64 mask = (p_shift >= 64) ? 0xFFFFFFFFFFFFFFFF : ((1ULL << p_shift) - 1);
                                bound_val |= mask;
                            }
                            // Bound(1, x): lower

                            // Distance = |Q - Bound|
                            u64 dist = (Q_item > bound_val) ? (Q_item - bound_val) : (bound_val - Q_item);

                            // get r^S
                            u64 current_r_ptr = r_ptr_base + v * num_components;

                            // for b0 = (1, r_1, ..., r_p)
                            b0[row_idx][0] = 1; 
                            for (u32 h = 1; h <= p_norm; ++h) {
                                b0[row_idx][h] = sender_rukv[current_r_ptr + (h - 1)].mData[0];
                            }

                            //  b1 = (dist^p, p*dist^{p-1}, ..., 1)
                            //  b1[h] = C(p, h) * dist^{p-h}
                            for (u32 h = 0; h <= p_norm; ++h) {
                                u64 coeff = nCr(p_norm, h);
                                u64 dist_term = ipow(dist, p_norm - h);
                                b1[row_idx][h] = coeff * dist_term;
                            }

                            //  b2 = r_{p+1} 
                            b2[row_idx] = sender_rukv[current_r_ptr + p_norm].mData[0];
                        }

                        row_idx++;
                    }
                }
            }
        }

        //for protocol 8
        //prepare ECIPS's input
        //sender as ECIPS's receiver, input (b0, b1, b2)

        //change input b_{u,\sigma,k,v} to 'b_{u,k,v}' = b_{u,k,\sigam,v}
        //now v include "v" and "\sigma"
        // --- Data Transformation for ECIPS ---
        auto b0_ecips = change_input_2d(b0, numBins, dimension, prefixes_size);
        auto b1_ecips = change_input_2d(b1, numBins, dimension, prefixes_size);
        auto b2_ecips = change_input_1d(b2, numBins, dimension, prefixes_size);


        std::vector<u64> ecips_share_R;//Rand^S_u
        receiver_ecips(b0_ecips, b1_ecips, b2_ecips, numBins, delta, dimension, p_norm, chl, ecips_share_R);

        //for protocol 9
        //use ssIFmat 
        BitVector ssIFmat_output(numBins);
        ssIFmatSender(numBins, delta, dimension, p_norm, chl, ecips_share_R, ssIFmat_output);

        //for protocol 10
        //use PS

        //bit change to u8
        std::vector<u8> before_Pi_vec(numBins);
        for (u32 i = 0; i < numBins; i++)
        {
            if (ssIFmat_output[i] == 0)
            {
                before_Pi_vec[i] = 0;
            }else{
                before_Pi_vec[i] = 1;
            }
            
        }

        std::vector<u8> ps_output(before_Pi_vec);

        Shuffle2Party_u8 shuffleParty(1, numBins);

        shuffleParty.getShareCorrelation();
        //run permute + shuffle with PI
        coproto::sync_wait(shuffleParty.run(chl, ps_output));

        for (u32 i = 0; i < numBins; i++)
        {
            ps_output[i] = ps_output[i] & 1;
        }
        
        std::vector<u32> mPi(numBins);
        mPi = shuffleParty.mPi;

        std::vector<u8> after_Pi_vec(before_Pi_vec);
        permuteU8(mPi, after_Pi_vec);

        std::vector<u64> Q_star(numBins); 

        //problem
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
            u64 swap_or_not = after_Pi_vec[i] ^ ps_output[i];
            if (swap_or_not == 0)
            {
                m0_vec[i] = BLOCK_ABORT;
                m1_vec[i] = block(0, after_Pi_Q[i]);
            }else if (swap_or_not == 1){
                m0_vec[i] = block(0, after_Pi_Q[i]);
                m1_vec[i] = BLOCK_ABORT;
            }
            
        }

        u64 numOTs = numBins;
        runSilentOTSender(numOTs, chl, m0_vec, m1_vec);
        
    }
    else if(idx == 1)
    {
        std::vector<std::vector<u64>> simple_item_index;
        std::vector<block> receiver_rukp;
        //do spatial hash and generate Receiver's input for opprf (Receiver as the Sender in opprf)
        // protocol phase 1 - 5 
        receiver_soprf_num = 0;
        receiver_rukp = receiver_dIDG_with_opprf_lp(numElements_m, numElements_n, delta, dimension, p_norm, chl, input, simple_item_index, receiver_soprf_num);

        u32 numBins = simple_item_index.size();

        u32 num_components = p_norm + 1;
        u32 prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1; 
        
        u64 a_size = numBins * 2 * dimension * prefixes_size;
        std::vector<std::vector<u64>> a0(a_size);
        std::vector<u64> a2(a_size);
        
        u64 row_idx = 0; 
        //for protocol step 7
        //get a0, a2
        for (u32 i = 0; i < numBins; ++i) 
        {

            for (u32 sigma = 0; sigma < 2; ++sigma) 
            {
                for (u32 k = 0; k < dimension; ++k) 
                {
                    u64 r_ptr = i * dimension * num_components + k * num_components;
                    
                    for (u32 v = 0; v < prefixes_size; ++v) 
                    {
                        a0[row_idx].resize(num_components);
                        
                        // a0 = (0, -r_1, ..., -r_p)
                        a0[row_idx][0] = 0; 
                        
                        for (u32 h = 1; h <= p_norm; ++h) {

                            u64 r_val = receiver_rukp[r_ptr + (h - 1)].mData[0];
                            a0[row_idx][h] = 0 - r_val;
                        }
                        
                        // a2 = r_{p+1}
                        a2[row_idx] = receiver_rukp[r_ptr + p_norm].mData[0];
                        
                        row_idx++;
                    }
                }
            }
        }

        //for protocol 8
        //prepare ECIPS's input
        //receiver as ECIPS's sender, input (a0, a2)

        // --- Data Transformation for ECIPS ---
        auto a0_ecips = change_input_2d(a0, numBins, dimension, prefixes_size);
        auto a2_ecips = change_input_1d(a2, numBins, dimension, prefixes_size);

        std::vector<u64> ecips_share_S; //Rand^R_u
        sender_ecips(a0_ecips, a2_ecips, numBins, delta, dimension, p_norm, chl, ecips_share_S);
        //for protocol 9
        //use ssIFmat 
        BitVector ssIFmat_output(numBins);
        ssIFmatReceiver(numBins, delta, dimension, p_norm, chl, ecips_share_S, ssIFmat_output);
        //for protocol 10
        //use PS

        //bit change to u8
        std::vector<u8> ps_input(numBins);
        for (u32 i = 0; i < numBins; i++)
        {
            if (ssIFmat_output[i] == 0)
            {
                ps_input[i] = 0;
            }else{
                ps_input[i] = 1;
            }
            
        }

        // permute + shuffle vecSlabel: input data
        Shuffle2Party_u8 shuffleParty(0, numBins);
        shuffleParty.getShareCorrelation();

        std::vector<u8> ps_output(ps_input);
        coproto::sync_wait(shuffleParty.run(chl, ps_output));  

        BitVector real_choice_bit(numBins);
        for (u32 i = 0; i < numBins; i++)
        {
            ps_output[i] = ps_output[i] & 1;
            real_choice_bit[i] = ps_output[i];
        }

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