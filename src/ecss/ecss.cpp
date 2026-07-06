#include "ecss/ecss.h"

using namespace osuCrypto;
namespace cp = coproto;

u64 max_dimension = 10;
u64 max_numBin_size = 356; 

std::vector<u64> batchShareTrans(const BitVector& input_set, u64 prefixes_size) {
    u64 total_bits = input_set.size();
    
    // if (total_bits % prefixes_size != 0) {
    //     cerr << "Error: Total input size (" << total_bits 
    //          << ") is not a multiple of group length prefixes_size (" << prefixes_size << ")." << endl;
    //     return {};
    // }

    u64 num_groups = total_bits / prefixes_size; 
    u64 eta = (u64)std::ceil(std::log2(prefixes_size));

    std::vector<u64> results(num_groups, 0);

    for (u64 g = 0; g < num_groups; ++g) {
        
        u64 base_offset = g * prefixes_size; 
        u64 coordinate = 0;     

        for (u64 alpha = 0; alpha < eta; ++alpha) {
            u8 sum = 0;

            u64 step = 1ULL << (alpha + 1);
            u64 block_len = 1ULL << alpha;

            for (u64 i = block_len; i < prefixes_size; i += step) {
                for (u64 j = 0; j < block_len && (i + j) < prefixes_size; ++j) {
                    if (input_set[base_offset + i + j]) {
                        sum ^= 1;
                    }
                }
            }

            if (sum) {
                coordinate |= (1ULL << alpha);
            }
        }

        results[g] = coordinate;
    }

    return results;
}

//Run the numbins ecs operation, get Rand_Su
void sender_ecs(std::vector<block> &sender_input, u32 numBins, u32 delta, u32 dimension, Socket &chl){

    PRNG prng(sysRandomSeed());
    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
    
    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // sender_input.size() = numBins * dimension * prefixes_size
    u64 numElements = sender_input.size();
    
    //ECS phase 1: do ps
    //sender as PS's receiver with Pi
    //query real size
    Shuffle2Party shuffleParty(1, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);

    //do permute + shuffle
    std::vector<block> vec_prime(numElements); 
    coproto::sync_wait(shuffleParty.run(chl, vec_prime));

    //ECS phase 2
    //get mPi
    std::vector<u32> mPi = shuffleParty.mPi;
    std::vector<block> permuted_input(sender_input);
    permute(mPi, permuted_input);

    //for ecs phase 3
    std::vector<block> before_ss_peqt(numElements);
    mMatrix<u8> ssPEQT_input(numElements, sizeof(u64));
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_one = permuted_input[i].mData[1] + vec_prime[i].mData[1];
        u64 block_member_zero = permuted_input[i].mData[0] - vec_prime[i].mData[0];
        before_ss_peqt[i] = block(block_member_one, block_member_zero);
        memcpy(&ssPEQT_input(i, 0), &block_member_zero, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

    //for ecs phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit(num_or);
    for (u64 i = 0; i < num_or; i++)
    {
        for (u64 j = 0; j < prefixes_size; j++)
        {
            u64 index = i *prefixes_size + j;
            xor_bit[i] ^= ssPEQT_output[index];
        }
        
    }
    
    //for ecs phase 5
    //we need ShareTrans function
    std::vector<u64> share_trans_output = batchShareTrans(ssPEQT_output, prefixes_size);
    //for ecs phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> m0_vec(numOTs);
    std::vector<block> m1_vec(numOTs);
    u64 l_size = (u64)prefixes_size;
    
    for (u32 i = 0; i < numOTs; i++)
    {
        if (xor_bit[i] == 0)
        {
            u64 rk = prng.get<u64>() % l_size;
            m0_vec[i] = block(0, rk);
            m1_vec[i] = block(0, share_trans_output[i]);
        }else if (xor_bit[i] == 1)
        {
            u64 rk = prng.get<u64>() % l_size;
            m0_vec[i] = block(0, share_trans_output[i]);
            m1_vec[i] = block(0, rk);
        }
    }
    
    runSilentOTSender(numOTs, chl, m0_vec, m1_vec);

    //for ecs phase 8
    //get mask
    std::vector<u64> mask(numOTs);
    for (u64 i = 0; i < numBins; i++)
    {
        u64 temp = 0;
        for (u64 j = 0; j < dimension - 1; j++)
        {
            u64 index = i * dimension + j;
            mask[index] = prng.get<u64>();
            temp -= mask[index];
        }
        u64 mask_d_index = (i + 1) * dimension - 1;
        mask[mask_d_index] = temp;
        
    }

    //for ecs phase 9
    //get l choose one OT's input
    //we  implement the batch l choose one OT
    u64 k_num_of_ot = (u64)std::ceil(std::log2(prefixes_size));
    u64 message_size = (1 << k_num_of_ot) ;
    std::vector<u64> messages(numBins * dimension * message_size);
    for (u64 i = 0; i < numOTs; i++)
    {
        for(u64 j = 0; j < message_size; j++){
            u64 index = i * message_size + j;
            u64 real_index = i * prefixes_size + j;
            if (j < prefixes_size)
            {
                messages[index] =  before_ss_peqt[real_index].mData[1] + mask[i];
            }else{
                messages[index] = prng.get<u64>();
            }
            
        }
    }
    //L choose one OT
    run_N_Sender(numOTs, k_num_of_ot, messages, chl, prefixes_size);
    
}




//Run the numbins ecs operation, get Rand_Su
void receiver_ecs(std::vector<block> &receiver_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &receiver_output){

    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
    
    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v    
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // u64 maxElements = max_set_size * max_dimension * prefixes_size;
    // receiver_input.size() = numBins * dimension * prefixes_size
    u64 numElements = receiver_input.size();
    
    //ECS phase 1: do ps
    //receiver as PS's sender
    //query real size
    Shuffle2Party shuffleParty(0, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);

    //do permute + shuffle
    std::vector<block> before_ss_peqt(receiver_input); 
    coproto::sync_wait(shuffleParty.run(chl, before_ss_peqt));

    //for ecs phase 3
    //for ssPEQT
    mMatrix<u8> ssPEQT_input(numElements, sizeof(u64));
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_zero = before_ss_peqt[i].mData[0];
        memcpy(&ssPEQT_input(i, 0), &block_member_zero, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    
    //for ecs phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit(num_or);
    for (u64 i = 0; i < num_or; i++)
    {
        for (u64 j = 0; j < prefixes_size; j++)
        {
            u64 index = i *prefixes_size + j;
            xor_bit[i] ^= ssPEQT_output[index];
        }
        
    }

    //for ecs phase 5
    //we need ShareTrans function
    std::vector<u64> share_trans_output = batchShareTrans(ssPEQT_output, prefixes_size);


    //for ecs phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> ot_res(numOTs);
    runSilentOTReceiver(numOTs, chl, xor_bit, ot_res);

    std::vector<u64> vk_ba(numOTs);
    for (u64 i = 0; i < numOTs; i++)
    {
        u64 real_ot_res = ot_res[i].mData[0];
        vk_ba[i] = real_ot_res ^ share_trans_output[i];
    }

    //for ecs phase 9
    u64 k_num_of_ot = (u64)std::ceil(std::log2(prefixes_size));
    std::vector<u64> received_messages;
    run_N_Receiver(numOTs, k_num_of_ot, vk_ba, received_messages, chl, prefixes_size);

    //for ecs phase 10
    receiver_output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u64 sum = 0;
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            // u64 real_index = i* dimension + vk_ba[index];
            u64 real_index = (i * dimension + j) * prefixes_size + vk_ba[index];
            u64 sum_part =  before_ss_peqt[real_index].mData[1] + received_messages[index];
            sum += sum_part;
        }
        receiver_output[i] = sum;
    }

}



void sender_ecss(std::vector<block> &sender_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &sender_output){

    PRNG prng(sysRandomSeed());
    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
    
    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // sender_input.size() = numBins * dimension * prefixes_size
    u64 numElements = sender_input.size();
    
    //ECSS phase 1: do ps
    //sender as PS's receiver with Pi
    //query real size
    Shuffle2Party shuffleParty(1, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);

    //do permute + shuffle
    std::vector<block> vec_prime(numElements); 
    coproto::sync_wait(shuffleParty.run(chl, vec_prime));

    //ECSS phase 2
    //get mPi
    std::vector<u32> mPi = shuffleParty.mPi;
    std::vector<block> permuted_input(sender_input);
    permute(mPi, permuted_input);

    //for ecss phase 3
    std::vector<block> before_ss_peqt(numElements);
    mMatrix<u8> ssPEQT_input(numElements, sizeof(u64));
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_one = permuted_input[i].mData[1] + vec_prime[i].mData[1];
        u64 block_member_zero = permuted_input[i].mData[0] - vec_prime[i].mData[0];
        before_ss_peqt[i] = block(block_member_one, block_member_zero);
        memcpy(&ssPEQT_input(i, 0), &block_member_zero, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

    //for ecss phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit(num_or);
    for (u64 i = 0; i < num_or; i++)
    {
        for (u64 j = 0; j < prefixes_size; j++)
        {
            u64 index = i *prefixes_size + j;
            xor_bit[i] ^= ssPEQT_output[index];
        }
        
    }
    
    //for ecss phase 5
    //we need ShareTrans function
    std::vector<u64> share_trans_output = batchShareTrans(ssPEQT_output, prefixes_size);
    //for ecss phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> m0_vec(numOTs);
    std::vector<block> m1_vec(numOTs);
    u64 l_size = (u64)prefixes_size;
    
    for (u32 i = 0; i < numOTs; i++)
    {
        if (xor_bit[i] == 0)
        {
            u64 rk = prng.get<u64>() % l_size;
            m0_vec[i] = block(0, rk);
            m1_vec[i] = block(0, share_trans_output[i]);
        }else if (xor_bit[i] == 1)
        {
            u64 rk = prng.get<u64>() % l_size;
            m0_vec[i] = block(0, share_trans_output[i]);
            m1_vec[i] = block(0, rk);
        }
    }
    
    runSilentOTSender(numOTs, chl, m0_vec, m1_vec);

    //for ecss phase 8
    //get mask
    //also for ecss phase 10, compute sum_mask
    sender_output.resize(numBins);
    std::vector<u64> mask(numOTs);
    for (u64 i = 0; i < numBins; i++)
    {
        u64 temp = 0;
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            mask[index] = prng.get<u64>();
            temp -= mask[index];
        }
        sender_output[i] = temp;     
    }

    //for ecss phase 9
    //get l choose one OT's input
    //we  implement the batch l choose one OT
    u64 k_num_of_ot = (u64)std::ceil(std::log2(prefixes_size));
    u64 message_size = (1 << k_num_of_ot) ;
    std::vector<u64> messages(numBins * dimension * message_size);
    for (u64 i = 0; i < numOTs; i++)
    {
        for(u64 j = 0; j < message_size; j++){
            u64 index = i * message_size + j;
            u64 real_index = i * prefixes_size + j;
            if (j < prefixes_size)
            {
                messages[index] =  before_ss_peqt[real_index].mData[1] + mask[i];
            }else{
                messages[index] = prng.get<u64>();
            }
            
        }
    }
    //L choose one OT
    run_N_Sender(numOTs, k_num_of_ot, messages, chl, prefixes_size);



}

void receiver_ecss(std::vector<block> &receiver_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &receiver_output){

    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
    
    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v    
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // u64 maxElements = max_set_size * max_dimension * prefixes_size;
    // receiver_input.size() = numBins * dimension * prefixes_size
    u64 numElements = receiver_input.size();
    
    //ECSS phase 1: do ps
    //receiver as PS's sender
    //query real size
    Shuffle2Party shuffleParty(0, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);

    //do permute + shuffle
    std::vector<block> before_ss_peqt(receiver_input); 
    coproto::sync_wait(shuffleParty.run(chl, before_ss_peqt));

    //for ecss phase 3
    //for ssPEQT
    mMatrix<u8> ssPEQT_input(numElements, sizeof(u64));
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_zero = before_ss_peqt[i].mData[0];
        memcpy(&ssPEQT_input(i, 0), &block_member_zero, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    
    //for ecss phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit(num_or);
    for (u64 i = 0; i < num_or; i++)
    {
        for (u64 j = 0; j < prefixes_size; j++)
        {
            u64 index = i *prefixes_size + j;
            xor_bit[i] ^= ssPEQT_output[index];
        }
        
    }

    //for ecss phase 5
    //we need ShareTrans function
    std::vector<u64> share_trans_output = batchShareTrans(ssPEQT_output, prefixes_size);


    //for ecss phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> ot_res(numOTs);
    runSilentOTReceiver(numOTs, chl, xor_bit, ot_res);

    std::vector<u64> vk_ba(numOTs);
    for (u64 i = 0; i < numOTs; i++)
    {
        u64 real_ot_res = ot_res[i].mData[0];
        vk_ba[i] = real_ot_res ^ share_trans_output[i];
    }

    //for ecss phase 9
    u64 k_num_of_ot = (u64)std::ceil(std::log2(prefixes_size));
    std::vector<u64> received_messages;
    run_N_Receiver(numOTs, k_num_of_ot, vk_ba, received_messages, chl, prefixes_size);

    //for ecss phase 10
    receiver_output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u64 sum = 0;
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            // u64 real_index = i* dimension + vk_ba[index];
            u64 real_index = (i * dimension + j) * prefixes_size + vk_ba[index];
            u64 sum_part =  before_ss_peqt[real_index].mData[1] + received_messages[index];
            sum += sum_part;
        }
        receiver_output[i] = sum;
    }    
}




void sender_ecips(std::vector<std::vector<u64>> a0, std::vector<u64> a2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &sender_output)
{

    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1;
    //num_rows = real_prefixes_size = 2 * prefixes_size
    u64 num_rows = a0.size();
    u32 prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;

    //for ecips phase 1 : do PS
    //sender as PS's receiver with PI
    std::vector<std::vector<u64>> b0_share_S(num_rows, std::vector<u64>(num_components));
    std::vector<std::vector<u64>> b1_share_S(num_rows, std::vector<u64>(num_components));
    std::vector<u64> b2_share_S(num_rows);

    std::vector<u32> mPi;
    u64 maxElements = max_numBin_size * max_dimension * (prefixes_size * 2);
    for (u32 col = 0; col < num_components; ++col) {
        std::vector<block> col_data(num_rows); 
        
        // ECIPS S acts as PS Receiver (Party 1)
        Shuffle2Party shuffle(1, num_rows);
        shuffle.getShareCorrelation(maxElements);

        //get mPi
        if (mPi.empty()) mPi = shuffle.mPi;

        coproto::sync_wait(shuffle.run(chl, col_data));

        for (size_t i = 0; i < num_rows; ++i) 
        {
            b0_share_S[i][col] = col_data[i].mData[0];
        }

    }

    // 2. Receive Shuffle b1
    for (u32 col = 0; col < num_components; ++col) {
        std::vector<block> col_data(num_rows);

        Shuffle2Party shuffle(1, num_rows);
        shuffle.getShareCorrelation(maxElements);

        coproto::sync_wait(shuffle.run(chl, col_data));

        for (size_t i = 0; i < num_rows; ++i)
        {
            b1_share_S[i][col] = col_data[i].mData[0];
        }
    }

    // 3. Receive Shuffle b2
    {
        std::vector<block> col_data(num_rows);

        Shuffle2Party shuffle(1, num_rows);
        shuffle.getShareCorrelation(maxElements);

        coproto::sync_wait(shuffle.run(chl, col_data));

        for (size_t i = 0; i < num_rows; ++i) 
        {
            b2_share_S[i] = col_data[i].mData[0];
        }
    }

    //for ecips phase 2
    //compute tilde_a0 and tilde_a2
    std::vector<std::vector<u64>> tilde_a0(num_rows, std::vector<u64>(num_components));
    std::vector<u64> tilde_a2(num_rows);

    for (size_t i = 0; i < num_rows; ++i) {
        u32 src = mPi[i];

        // tilde_a0 = b_share + perm(a0)
        for (u32 h = 0; h < num_components; ++h) {
            tilde_a0[i][h] = b0_share_S[i][h] + a0[src][h]; 
        }

        // tilde_a2 = perm(a2) - b_share
        tilde_a2[i] = a2[src] - b2_share_S[i];
    }

    //for ecips phase 3
    //use ssPEQT
    u64 numElements = tilde_a2.size();
    std::vector<u64> before_ss_peqt(numElements);
    mMatrix<u8> ssPEQT_input(numElements, sizeof(u64));
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < numElements; i++)
    {
        u64 temp = tilde_a2[i];
        before_ss_peqt[i] = temp;
        memcpy(&ssPEQT_input(i, 0), &temp, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

    //for ecips phase 4
    //optimization phase 4
    //replace OR phase with (do xor per 2l bit)
    u64 num_or = numBins * dimension;
    u64 real_prefixes_size = (u64)prefixes_size * 2;
    BitVector xor_bit(num_or);
    for (u64 i = 0; i < num_or; i++)
    {
        for (u64 j = 0; j <  real_prefixes_size; j++)
        {
            u64 index = i * real_prefixes_size + j;
            xor_bit[i] ^= ssPEQT_output[index];
        }
        
    }

    //for ecips phase 5
    //we need ShareTrans function
    
    std::vector<u64> share_trans_output = batchShareTrans(ssPEQT_output, real_prefixes_size);

    //for ecips phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> m0_vec(numOTs);
    std::vector<block> m1_vec(numOTs);
    u64 l_size = real_prefixes_size;
    
    for (u32 i = 0; i < numOTs; i++)
    {
        if (xor_bit[i] == 0)
        {
            u64 rk = prng.get<u64>() % l_size;
            m0_vec[i] = block(0, rk);
            m1_vec[i] = block(0, share_trans_output[i]);
        }else if (xor_bit[i] == 1)
        {
            u64 rk = prng.get<u64>() % l_size;
            m0_vec[i] = block(0, share_trans_output[i]);
            m1_vec[i] = block(0, rk);
        }
    }
    
    runSilentOTSender(numOTs, chl, m0_vec, m1_vec);

    //for ecips phase 8
    //get mask
    std::vector<std::vector<u64>> mask0(numOTs, std::vector<u64>(num_components));
    std::vector<std::vector<u64>> mask1(numOTs, std::vector<u64>(num_components));
    std::vector<u64> mask2(numOTs);
    

    for (u64 i = 0; i < numOTs; ++i) {
        for (u32 h = 0; h < num_components; ++h) {
            mask0[i][h] = prng.get<u64>();
            mask1[i][h] = prng.get<u64>();
        }
        mask2[i] = prng.get<u64>();
    }


    //for ecips phase 9
    //get l choose one OT's input
    //we  implement the batch l choose one OT

    // Payload = vector a0 (p+1) + vector b1 (p+1) + scalar (1)
    u64 payload_len = num_components + num_components + 1;
    u64 k_num_of_ot = (u64)std::ceil(std::log2(real_prefixes_size));
    u64 message_size = (1 << k_num_of_ot) ;
    u64 total_u64_OTs = numOTs * payload_len;

    std::vector<u64> ot_messages(total_u64_OTs * message_size, 0);

    // for 2 * num_components + 1 long vector, we need change LChooseOne OT' input 
    for (u64 i = 0; i < numOTs; ++i) {
        for (u64 v = 0; v < real_prefixes_size; ++v) { 
            
            u64 row_idx = i * real_prefixes_size + v;

            // --- Payload ---
            
            // Part A: tilde_a0 + mask0
            for (u32 h = 0; h < num_components; ++h) {

                u64 val = tilde_a0[row_idx][h] + mask0[i][h];

                u64 ot_idx = i * payload_len + h; 
                ot_messages[ot_idx * message_size + v] = val;

            }

            // Part B: b1_share_S + mask1
            for (u32 h = 0; h < num_components; ++h) {

                u64 val = b1_share_S[row_idx][h] + mask1[i][h];
                
                u64 offset = num_components + h;
                u64 ot_idx = i * payload_len + offset;
                ot_messages[ot_idx * message_size + v] = val;

            }

            // Part C: InnerProduct + mask2
            u64 ip_val = 0;
            for (u32 h = 0; h < num_components; ++h) {
                ip_val += tilde_a0[row_idx][h] * b1_share_S[row_idx][h];
            }
            u64 val = ip_val + mask2[i];
            
            u64 offset = 2 * num_components;
            u64 ot_idx = i * payload_len + offset;
            ot_messages[ot_idx * message_size + v] = val;
        }
    }

    //L choose one OT
    run_N_Sender(total_u64_OTs, k_num_of_ot, ot_messages, chl, real_prefixes_size);

    //use one bit to keep connect
    // char sync_ack = 0;
    // coproto::sync_wait(chl.recv(sync_ack)); 
    // coproto::sync_wait(chl.send(sync_ack)); 
    // coproto::sync_wait(chl.flush());        

    //for ecips phase 10
    //use OT base secure inner product 
    //sender has a
    u64 num_ip_instances = numOTs;
    //vector length of a          
    u64 vec_len = 2 * num_components;       
    u64 total_oles = num_ip_instances * vec_len; 

    // get a_vec (Sender input mask0 || mask1)
    std::vector<u64> a_vec(total_oles);
    u64 ptr = 0;
    
    for(u64 i = 0; i < num_ip_instances; ++i) {

        for(u32 h = 0; h < num_components; ++h) {
            a_vec[ptr++] = mask0[i][h];
        }

        for(u32 h = 0; h < num_components; ++h) {
            a_vec[ptr++] = mask1[i][h];
        }
    }

    std::vector<u64> b_vec_dummy; 

    // idx=0, verbose=false, dimension=vec_len, numOLEs=total_oles
    InnerProductSender(0, false, vec_len, total_oles, a_vec, chl, b_vec_dummy);

    //ecips phase 11
    sender_output.resize(numBins); 

    for (u32 u = 0; u < numBins; ++u) 
    {
        u64 current_bin_mask_sum = 0;

        for (u32 k = 0; k < dimension; ++k) 
        {
            u64 flat_idx = u * dimension + k;
            
            current_bin_mask_sum += mask2[flat_idx];
        }

        u64 os_u = 0 - current_bin_mask_sum;
        sender_output[u] = os_u;
    }


}


void receiver_ecips(std::vector<std::vector<u64>> b0, std::vector<std::vector<u64>> b1, std::vector<u64> b2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &receiver_output){

    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1;
    u64 num_rows = b0.size();
    u32 prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;

    std::vector<std::vector<u64>> b0_share_R(num_rows, std::vector<u64>(num_components));
    std::vector<std::vector<u64>> b1_share_R(num_rows, std::vector<u64>(num_components));
    std::vector<u64> b2_share_R(num_rows);

    u64 maxElements = max_numBin_size * max_dimension * (prefixes_size * 2);
    // 1. Shuffle b0 (p+1 column)
    for (u32 col = 0; col < num_components; ++col) {
        std::vector<block> col_data(num_rows);
        for (size_t i = 0; i < num_rows; ++i) 
        {
            col_data[i] = block(0, b0[i][col]);
        }

        // ECIPS R acts as PS Sender (Party 0)
        Shuffle2Party shuffle(0, num_rows);
        shuffle.getShareCorrelation(maxElements);
        coproto::sync_wait(shuffle.run(chl, col_data));

        for (size_t i = 0; i < num_rows; ++i) 
        {
            b0_share_R[i][col] = col_data[i].mData[0];
        }
    }

    // 2. Shuffle b1 (p+1 column)
    for (u32 col = 0; col < num_components; ++col) {
        std::vector<block> col_data(num_rows);
        for (size_t i = 0; i < num_rows; ++i) 
        {
            col_data[i] = block(0, b1[i][col]);
        }

        Shuffle2Party shuffle(0, num_rows);
        shuffle.getShareCorrelation(maxElements);
        coproto::sync_wait(shuffle.run(chl, col_data));

        for (size_t i = 0; i < num_rows; ++i) 
        {
            b1_share_R[i][col] = col_data[i].mData[0];
        }
    }

    // 3. Shuffle b2 (1 column)
    {
        std::vector<block> col_data(num_rows);
        for (size_t i = 0; i < num_rows; ++i) 
        {
            col_data[i] = block(0, b2[i]);
        }

        Shuffle2Party shuffle(0, num_rows);
        shuffle.getShareCorrelation(maxElements);
        coproto::sync_wait(shuffle.run(chl, col_data));

        for (size_t i = 0; i < num_rows; ++i) 
        {
            b2_share_R[i] = col_data[i].mData[0];
        }
    }


    //for ecips phase 3
    //for ssPEQT
    u64 numElements = b2_share_R.size();
    mMatrix<u8> ssPEQT_input(numElements, sizeof(u64));
    for (u64 i = 0; i < numElements; i++)
    {
        u64 temp = b2_share_R[i];
        memcpy(&ssPEQT_input(i, 0), &temp, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);


    //for ecips phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numBins * dimension;
    BitVector xor_bit(num_or);
    for (u64 i = 0; i < num_or; i++)
    {
        for (u64 j = 0; j <  2 * prefixes_size; j++)
        {
            u64 index = i * ( 2 * prefixes_size) + j;
            xor_bit[i] ^= ssPEQT_output[index];
        }
        
    }

    //for ecips phase 5
    //we need ShareTrans function
    u64 real_prefixes_size = prefixes_size * 2;
    std::vector<u64> share_trans_output = batchShareTrans(ssPEQT_output, real_prefixes_size);

    //for ecips phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> ot_res(numOTs);
    runSilentOTReceiver(numOTs, chl, xor_bit, ot_res);

    std::vector<u64> vk_ba(numOTs);
    for (u64 i = 0; i < numOTs; i++)
    {
        u64 real_ot_res = ot_res[i].mData[0];
        vk_ba[i] = real_ot_res ^ share_trans_output[i];
    }

    //for ecips phase 9
    //get l choose one OT's input

    // get choice
    std::vector<u64> chosen_indices = vk_ba;

    u64 payload_len = num_components + num_components + 1;
    u64 total_u64_OTs = numOTs * payload_len;
    u64 l = prefixes_size * 2;
    u64 k_bits = (u64)std::ceil(std::log2(l));
    std::vector<u64> ot_choices(total_u64_OTs);
    for (u64 i = 0; i < numOTs; ++i) {
        u64 choice = chosen_indices[i];

        if (choice >= (1ULL << k_bits)) choice = 0; 

        for (u64 j = 0; j < payload_len; ++j) {
            ot_choices[i * payload_len + j] = choice;
        }
    }

    std::vector<u64> received_payloads;
    run_N_Receiver(total_u64_OTs, k_bits, ot_choices, received_payloads, chl, real_prefixes_size);

    //use one bit to keep connect
    // char sync_sig = 1;
    // coproto::sync_wait(chl.send(sync_sig)); 
    // coproto::sync_wait(chl.flush());        
    // coproto::sync_wait(chl.recv(sync_sig)); 


    // Unpacking
    // Receiver get (x_k, y_k, z_k)
    // x_k: vector (p+1)
    // y_k: vector (p+1)
    // z_k: scalar
    
    std::vector<std::vector<u64>> x_k(numOTs, std::vector<u64>(num_components));
    std::vector<std::vector<u64>> y_k(numOTs, std::vector<u64>(num_components));
    std::vector<u64> z_k(numOTs);

    for (u64 i = 0; i < numOTs; ++i) {
        // Part A: x_k
        for (u32 h = 0; h < num_components; ++h) {
            u64 ot_idx = i * payload_len + h;
            x_k[i][h] = received_payloads[ot_idx];
        }
        // Part B: y_k
        for (u32 h = 0; h < num_components; ++h) {
            u64 offset = num_components + h;
            u64 ot_idx = i * payload_len + offset;
            y_k[i][h] = received_payloads[ot_idx];
        }
        // Part C: z_k
        u64 offset = 2 * num_components;
        u64 ot_idx = i * payload_len + offset;
        z_k[i] = received_payloads[ot_idx];
    }


    //for ecips phase 10
    //use OT base secure inner product 

    u64 num_ip_instances = numOTs;
    u64 vec_len = 2 * num_components;
    u64 total_oles = num_ip_instances * vec_len;
    
    //get x_vec (Receiver input b_R1 || b_R0)
    std::vector<u64> x_vec(total_oles);
    u64 ptr = 0;

    for(u64 i = 0; i < num_ip_instances; ++i) {
        u64 idx = chosen_indices[i];

        if (idx >= l) {
            idx = 0; 
        }
        
        u64 row_idx = i * l + idx;
        // compute: <mask0 || mask1, b^R1 || b^R0>
        for(u32 h = 0; h < num_components; ++h) {
            x_vec[ptr++] = b1_share_R[row_idx][h];
        }
        // b^R0
        for(u32 h = 0; h < num_components; ++h) {
            x_vec[ptr++] = b0_share_R[row_idx][h];
        }
    }

    std::vector<u64> h_k_vec(num_ip_instances);
    
    InnerProductReceiver(1, false, vec_len, total_oles, x_vec, chl, h_k_vec);

    receiver_output.resize(numBins);

    for (u32 u = 0; u < numBins; ++u) 
    {
        u64 current_bin_total = 0;

        for (u32 k = 0; k < dimension; ++k) 
        {
            u64 i = u * dimension + k;

            u64 idx = chosen_indices[i];

            if (idx >= l) {
                idx = 0; 
            }
            
            u64 row_idx = i * l + idx; 

            u64 term1 = 0;
            u64 term2 = 0;
            u64 term3 = 0;
            
            for (u32 h = 0; h < num_components; ++h) {
                term1 += b0_share_R[row_idx][h] * b1_share_R[row_idx][h];
                term2 += x_k[i][h] * b1_share_R[row_idx][h];
                term3 += y_k[i][h] * b0_share_R[row_idx][h];
            }

            u64 term4 = z_k[i];
            u64 term5 = h_k_vec[i];

            current_bin_total += (term1 + term2 + term3 + term4 - term5);
        }

        receiver_output[u] = current_bin_total;
    }

}
