#include "apart/l_p_protocol_one.h"
#include "apart/prefix_policy.h"
#include "apart/l_p_protocol_profile.h"

using namespace oc;
namespace lp_profile = log_delta::apart_l_p::profile;


void L_P_FPSI_one(u32 idx, u32 numElements_n, u32 numElements_m, u32 dimension, u32 delta, u32 p_norm, std::vector<u64> &input, Socket &chl, std::vector<u64> &output)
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
    const bool use_sparse_prefix = log_delta::apart_prefix::useSparsePrefix();
    lp_profile::PhaseTrace trace("lp_apart_opprf_ecips_ssifmat_ps", idx);
    trace.count("dimension", dimension);
    trace.count("delta", delta);
    trace.count("p_norm", p_norm);

    //idx = 0 as sender
    if (idx == 0)
    {
        oc::CuckooIndex cuckoo;
        std::vector<u64> cuckoo_item_index;
        std::vector<block> sender_rukv;
        //do spatial hash and generate Sender's input for opprf (Sender as the receiver in opprf)
        // protocol phase 1 - 4
        //this rukv is r_u,sigma,k,v,h
        sender_rukv = sender_spatial_hash_with_opprf_lp(numElements_m, numElements_n, delta, dimension, p_norm, chl, input, cuckoo_item_index, use_sparse_prefix);
        trace.mark("spatial_hash_opprf");

        u32 numBins = cuckoo_item_index.size();
        u32 prefixes_size = log_delta::apart_prefix::lpPrefixSize(delta);
        trace.count("numBins", numBins);
        trace.count("prefixes_size", prefixes_size);

        // protocol phase 5-6
        u64 b_size = numBins * 2 * dimension * prefixes_size;
        u32 num_components = p_norm + 1;
        auto ecips_cell = [num_components](u64 row, u32 component) {
            return row * static_cast<u64>(num_components) + component;
        };
        std::vector<u64> b0(b_size * num_components);
        std::vector<u64> b1(b_size * num_components);
        std::vector<u64> b2(b_size);

        std::vector<block> prefixes;
        prefixes.reserve(prefixes_size);
        for (u32 i = 0; i < numBins; ++i)
        {
            u64 index = cuckoo_item_index[i];
            bool is_empty_bin = (index == empty_bin_tip);

            for (u32 k = 0; k < dimension; ++k)
            {
                prefixes.clear();
                u64 Q_item = 0;

                if (!is_empty_bin) {
                    Q_item = input[index * dimension + k];
                    log_delta::apart_prefix::lpPrefixPath(Q_item, delta, prefixes_size, prefixes);
                }

                for (u32 sigma = 0; sigma < 2; ++sigma)
                {
                    u64 vec_block_idx = (i * 2 * dimension + sigma * dimension + k);
                    u64 r_ptr_base = vec_block_idx * prefixes_size * num_components;

                    for (u32 v = 0; v < prefixes_size; ++v)
                    {
                        u64 row_idx = ecips_row_index(i, k, sigma, v, dimension, prefixes_size);
                        // for empty bin
                        // for protocol step 6
                        if (is_empty_bin || v >= prefixes.size())
                        {
                            for (u32 h = 0; h < num_components; ++h) {
                                b0[ecips_cell(row_idx, h)] = prng.get<u64>();
                                b1[ecips_cell(row_idx, h)] = prng.get<u64>();
                            }
                            b2[row_idx] = prng.get<u64>();
                        } else {
                            // for protocol step 5

                            // compute Bound and Distance
                            const u64 bound_val = lp_prefix_bound(prefixes[v], sigma);
                            const u64 dist = lp_abs_distance(Q_item, bound_val);

                            // get r^S
                            u64 current_r_ptr = r_ptr_base + v * num_components;

                            // for b0 = (1, r_1, ..., r_p)
                            b0[ecips_cell(row_idx, 0)] = 1;
                            for (u32 h = 1; h <= p_norm; ++h) {
                                b0[ecips_cell(row_idx, h)] = sender_rukv[current_r_ptr + (h - 1)].mData[0];
                            }

                            fill_lp_distance_basis(p_norm, dist, &b1[ecips_cell(row_idx, 0)]);

                            //  b2 = r_{p+1}
                            b2[row_idx] = sender_rukv[current_r_ptr + p_norm].mData[0];
                        }

                    }
                }
            }
        }
        trace.mark("ecips_input_build");

        //for protocol 8
        //prepare ECIPS's input
        //sender as ECIPS's receiver, input (b0, b1, b2)

        std::vector<u64> ecips_share_R;//Rand^S_u
        receiver_ecips_flat(b0, b1, b2, numBins, delta, dimension, p_norm, chl, ecips_share_R);
        trace.mark("ecips");

        //for protocol 9
        //use ssIFmat
        BitVector ssIFmat_output(numBins);
        ssIFmatSender(numBins, delta, dimension, p_norm, chl, ecips_share_R, ssIFmat_output);
        trace.mark("ssifmat");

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
        trace.mark("ps");

        for (u32 i = 0; i < numBins; i++)
        {
            ps_output[i] = ps_output[i] & 1;
        }

        std::vector<u32> mPi(numBins);
        mPi = shuffleParty.mPi;

        std::vector<u8> after_Pi_vec(before_Pi_vec);
        permuteU8(mPi, after_Pi_vec);

        std::vector<u64> Q_star(numBins);

        // The final OT payload reveals the sender's first coordinate for matched bins.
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
        trace.mark("final_ot");
        trace.print();

    }
    else if(idx == 1)
    {
        std::vector<std::vector<u64>> simple_item_index;
        std::vector<block> receiver_rukp;
        //do spatial hash and generate Receiver's input for opprf (Receiver as the Sender in opprf)
        // protocol phase 1 - 5
        u32 num_components = p_norm + 1;
        receiver_rukp = receiver_spatial_hash_with_opprf_lp(numElements_m, numElements_n, delta, dimension, p_norm, chl, input, simple_item_index, false, use_sparse_prefix);
        trace.mark("spatial_hash_opprf");

        u32 numBins = static_cast<u32>(receiver_rukp.size() / (static_cast<u64>(dimension) * num_components));
        u32 prefixes_size = log_delta::apart_prefix::lpPrefixSize(delta);
        trace.count("numBins", numBins);
        trace.count("prefixes_size", prefixes_size);

        u64 a_size = numBins * 2 * dimension * prefixes_size;
        auto ecips_cell = [num_components](u64 row, u32 component) {
            return row * static_cast<u64>(num_components) + component;
        };
        std::vector<u64> a0(a_size * num_components);
        std::vector<u64> a2(a_size);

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
                        u64 row_idx = ecips_row_index(i, k, sigma, v, dimension, prefixes_size);
                        // a0 = (0, -r_1, ..., -r_p)
                        a0[ecips_cell(row_idx, 0)] = 0;

                        for (u32 h = 1; h <= p_norm; ++h) {

                            u64 r_val = receiver_rukp[r_ptr + (h - 1)].mData[0];
                            a0[ecips_cell(row_idx, h)] = 0 - r_val;
                        }

                        // a2 = r_{p+1}
                        a2[row_idx] = receiver_rukp[r_ptr + p_norm].mData[0];

                    }
                }
            }
        }
        trace.mark("ecips_input_build");

        //for protocol 8
        //prepare ECIPS's input
        //receiver as ECIPS's sender, input (a0, a2)

        std::vector<u64> ecips_share_S; //Rand^R_u
        sender_ecips_flat(a0, a2, numBins, delta, dimension, p_norm, chl, ecips_share_S);
        trace.mark("ecips");
        //for protocol 9
        //use ssIFmat
        BitVector ssIFmat_output(numBins);
        ssIFmatReceiver(numBins, delta, dimension, p_norm, chl, ecips_share_S, ssIFmat_output);
        trace.mark("ssifmat");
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
        trace.mark("ps");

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
        trace.mark("final_ot");
        trace.print();

    }

}
