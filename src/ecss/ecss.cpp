#include "apart/l_infty_protocol_profile.h"
#include "apart/l_p_protocol_profile.h"
#include "ecss/ecss.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

using namespace osuCrypto;
namespace cp = coproto;
namespace li_profile = log_delta::apart_l_infty::profile;
namespace lp_profile = log_delta::apart_l_p::profile;

u64 max_dimension = 10;
u64 max_numBin_size = 356;

namespace {

void computeGroupXorAndShareTrans(const BitVector &input_set, u64 prefixes_size, BitVector &xor_bit, std::vector<u64> &share_trans_output)
{
    const u64 num_groups = input_set.size() / prefixes_size;
    xor_bit.resize(num_groups);
    share_trans_output.assign(num_groups, 0);

    for (u64 g = 0; g < num_groups; ++g) {
        const u64 base_offset = g * prefixes_size;
        u8 parity = 0;
        u64 coordinate = 0;

        for (u64 j = 0; j < prefixes_size; ++j) {
            if (input_set[base_offset + j]) {
                parity ^= 1;
                coordinate ^= j;
            }
        }

        xor_bit[g] = parity;
        share_trans_output[g] = coordinate;
    }
}

u32 inferLInftyPrefixSize(u64 input_size, u32 numBins, u32 dimension)
{
    const u64 group_count = static_cast<u64>(numBins) * dimension;
    if (group_count == 0 || input_size == 0 || input_size % group_count != 0) {
        throw std::runtime_error("invalid L-infty ECS input size");
    }

    const u64 prefixes_size = input_size / group_count;
    if (prefixes_size == 0 || prefixes_size > std::numeric_limits<u32>::max()) {
        throw std::runtime_error("invalid L-infty ECS prefix size");
    }

    return static_cast<u32>(prefixes_size);
}

u32 inferLpCoordinatePrefixSize(u64 input_size, u32 numBins, u32 dimension)
{
    const u64 group_count = static_cast<u64>(numBins) * dimension * 2;
    if (group_count == 0 || input_size == 0 || input_size % group_count != 0) {
        throw std::runtime_error("invalid Lp ECIPS input size");
    }

    const u64 prefixes_size = input_size / group_count;
    if (prefixes_size == 0 || prefixes_size > std::numeric_limits<u32>::max()) {
        throw std::runtime_error("invalid Lp ECIPS prefix size");
    }

    return static_cast<u32>(prefixes_size);
}

u64 lpEcipsPsCorrelationSize(u32 prefixes_size)
{
    return max_numBin_size * max_dimension * (static_cast<u64>(prefixes_size) * 2);
}

block packU64Pair(u64 low, u64 high)
{
    return block(high, low);
}

u64 unpackLow64(const block &value)
{
    return value.get<u64>()[0];
}

u64 unpackHigh64(const block &value)
{
    return value.get<u64>()[1];
}

} // namespace

std::vector<u64> batchShareTrans(const BitVector& input_set, u64 prefixes_size) {
    BitVector xor_bit;
    std::vector<u64> results;
    computeGroupXorAndShareTrans(input_set, prefixes_size, xor_bit, results);
    return results;
}

//Run the numbins ecs operation, get Rand_Su
void sender_ecs(std::vector<block> &sender_input, u32 numBins, u32 delta, u32 dimension, Socket &chl){
    li_profile::PhaseTrace trace("sender_ecs", 1);

    PRNG prng(sysRandomSeed());
    u64 numElements = sender_input.size();
    u32 prefixes_size = inferLInftyPrefixSize(numElements, numBins, dimension);

    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // sender_input.size() = numBins * dimension * prefixes_size

    //ECS phase 1: do ps
    //sender as PS's receiver with Pi
    //query real size
    Shuffle2Party shuffleParty(1, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);
    trace.mark("ps_correlation");

    //do permute + shuffle
    std::vector<block> vec_prime(numElements);
    coproto::sync_wait(shuffleParty.run(chl, vec_prime));
    trace.mark("shuffle_ps");

    //ECS phase 2
    //get mPi
    const auto &mPi = shuffleParty.mPi;
    std::vector<block> permuted_input(sender_input);
    permute(mPi, permuted_input);

    //for ecs phase 3
    std::vector<block> before_ss_peqt(numElements);
    u32 keyBitLength = ssPEQTStatKeyBitLength(numElements);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(numElements, keyByteLength, AllocType::Uninitialized);
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_one = permuted_input[i].mData[1] + vec_prime[i].mData[1];
        u64 block_member_zero = permuted_input[i].mData[0] - vec_prime[i].mData[0];
        before_ss_peqt[i] = block(block_member_one, block_member_zero);
        setSSPEQTMatrixRow(ssPEQT_input, i, block_member_zero, keyByteLength);
    }
    trace.mark("sspeqt_input");

    BitVector ssPEQT_output;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    trace.mark("sspeqt");

    //for ecs phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit;
    std::vector<u64> share_trans_output;
    computeGroupXorAndShareTrans(ssPEQT_output, prefixes_size, xor_bit, share_trans_output);
    trace.mark("xor_share_trans");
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
    trace.mark("two_choice_ot_input");

    runSilentOTSender(numOTs, chl, m0_vec, m1_vec);
    trace.mark("two_choice_ot");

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
    trace.mark("mask_build");

    //for ecs phase 9
    //get l choose one OT's input
    //we  implement the batch l choose one OT
    u64 k_num_of_ot = (u64)std::ceil(std::log2(prefixes_size));
    u64 message_size = prefixes_size;
    std::vector<u64> messages(numBins * dimension * message_size);
    for (u64 i = 0; i < numOTs; i++)
    {
        for(u64 j = 0; j < message_size; j++){
            u64 index = i * message_size + j;
            u64 real_index = i * prefixes_size + j;
            messages[index] =  before_ss_peqt[real_index].mData[1] + mask[i];
        }
    }
    trace.mark("n_choice_ot_input");
    //L choose one OT
    run_N_Sender(numOTs, k_num_of_ot, messages, chl, prefixes_size);
    trace.mark("n_choice_ot");
    trace.print();

}




//Run the numbins ecs operation, get Rand_Su
void receiver_ecs(std::vector<block> &receiver_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &receiver_output){
    li_profile::PhaseTrace trace("receiver_ecs", 0);

    u64 numElements = receiver_input.size();
    u32 prefixes_size = inferLInftyPrefixSize(numElements, numBins, dimension);

    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // u64 maxElements = max_set_size * max_dimension * prefixes_size;
    // receiver_input.size() = numBins * dimension * prefixes_size

    //ECS phase 1: do ps
    //receiver as PS's sender
    //query real size
    Shuffle2Party shuffleParty(0, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);
    trace.mark("ps_correlation");

    //do permute + shuffle
    std::vector<block> before_ss_peqt(receiver_input);
    coproto::sync_wait(shuffleParty.run(chl, before_ss_peqt));
    trace.mark("shuffle_ps");

    //for ecs phase 3
    //for ssPEQT
    u32 keyBitLength = ssPEQTStatKeyBitLength(numElements);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(numElements, keyByteLength, AllocType::Uninitialized);
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_zero = before_ss_peqt[i].mData[0];
        setSSPEQTMatrixRow(ssPEQT_input, i, block_member_zero, keyByteLength);
    }
    trace.mark("sspeqt_input");

    BitVector ssPEQT_output;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    trace.mark("sspeqt");

    //for ecs phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit;
    std::vector<u64> share_trans_output;
    computeGroupXorAndShareTrans(ssPEQT_output, prefixes_size, xor_bit, share_trans_output);
    trace.mark("xor_share_trans");


    //for ecs phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> ot_res(numOTs);
    runSilentOTReceiver(numOTs, chl, xor_bit, ot_res);
    trace.mark("two_choice_ot");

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
    trace.mark("n_choice_ot");

    //for ecs phase 10
    receiver_output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u64 sum = 0;
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            // u64 real_index = i* dimension + vk_ba[index];
            u64 sum_part = received_messages[index];
            if (vk_ba[index] < prefixes_size) {
                u64 real_index = (i * dimension + j) * prefixes_size + vk_ba[index];
                sum_part += before_ss_peqt[real_index].mData[1];
            }
            sum += sum_part;
        }
        receiver_output[i] = sum;
    }
    trace.mark("output_sum");
    trace.print();

}



void sender_ecss(std::vector<block> &sender_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &sender_output){
    li_profile::PhaseTrace trace("sender_ecss", 1);

    PRNG prng(sysRandomSeed());
    u64 numElements = sender_input.size();
    u32 prefixes_size = inferLInftyPrefixSize(numElements, numBins, dimension);

    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // sender_input.size() = numBins * dimension * prefixes_size
    //ECSS phase 1: do ps
    //sender as PS's receiver with Pi
    //query real size
    Shuffle2Party shuffleParty(1, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);
    trace.mark("ps_correlation");

    //do permute + shuffle
    std::vector<block> vec_prime(numElements);
    coproto::sync_wait(shuffleParty.run(chl, vec_prime));
    trace.mark("shuffle_ps");

    //ECSS phase 2
    //get mPi
    const auto &mPi = shuffleParty.mPi;
    std::vector<block> permuted_input(sender_input);
    permute(mPi, permuted_input);

    //for ecss phase 3
    std::vector<block> before_ss_peqt(numElements);
    u32 keyBitLength = ssPEQTStatKeyBitLength(numElements);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(numElements, keyByteLength, AllocType::Uninitialized);
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_one = permuted_input[i].mData[1] + vec_prime[i].mData[1];
        u64 block_member_zero = permuted_input[i].mData[0] - vec_prime[i].mData[0];
        before_ss_peqt[i] = block(block_member_one, block_member_zero);
        setSSPEQTMatrixRow(ssPEQT_input, i, block_member_zero, keyByteLength);
    }
    trace.mark("sspeqt_input");

    BitVector ssPEQT_output;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    trace.mark("sspeqt");

    //for ecss phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit;
    std::vector<u64> share_trans_output;
    computeGroupXorAndShareTrans(ssPEQT_output, prefixes_size, xor_bit, share_trans_output);
    trace.mark("xor_share_trans");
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
    trace.mark("two_choice_ot");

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
    trace.mark("mask_build");

    //for ecss phase 9
    //get l choose one OT's input
    //we  implement the batch l choose one OT
    u64 k_num_of_ot = (u64)std::ceil(std::log2(prefixes_size));
    u64 message_size = prefixes_size;
    std::vector<u64> messages(numBins * dimension * message_size);
    for (u64 i = 0; i < numOTs; i++)
    {
        for(u64 j = 0; j < message_size; j++){
            u64 index = i * message_size + j;
            u64 real_index = i * prefixes_size + j;
            messages[index] =  before_ss_peqt[real_index].mData[1] + mask[i];
        }
    }
    trace.mark("n_choice_ot_input");
    //L choose one OT
    run_N_Sender(numOTs, k_num_of_ot, messages, chl, prefixes_size);
    trace.mark("n_choice_ot");
    trace.print();



}

void receiver_ecss(std::vector<block> &receiver_input, u32 numBins, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &receiver_output){
    li_profile::PhaseTrace trace("receiver_ecss", 0);

    u64 numElements = receiver_input.size();
    u32 prefixes_size = inferLInftyPrefixSize(numElements, numBins, dimension);

    //now we change the ps to separate_ps, for every prefixes_size do one ps
    //we generate enough permute, so we just need to read it

    // u * k * v
    u64 maxElements = max_numBin_size * max_dimension * prefixes_size;
    // u64 maxElements = max_set_size * max_dimension * prefixes_size;
    // receiver_input.size() = numBins * dimension * prefixes_size
    //ECSS phase 1: do ps
    //receiver as PS's sender
    //query real size
    Shuffle2Party shuffleParty(0, numElements);

    //read max size file
    shuffleParty.getShareCorrelation(maxElements);
    trace.mark("ps_correlation");

    //do permute + shuffle
    std::vector<block> before_ss_peqt(receiver_input);
    coproto::sync_wait(shuffleParty.run(chl, before_ss_peqt));
    trace.mark("shuffle_ps");

    //for ecss phase 3
    //for ssPEQT
    u32 keyBitLength = ssPEQTStatKeyBitLength(numElements);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(numElements, keyByteLength, AllocType::Uninitialized);
    for (u64 i = 0; i < numElements; i++)
    {
        u64 block_member_zero = before_ss_peqt[i].mData[0];
        setSSPEQTMatrixRow(ssPEQT_input, i, block_member_zero, keyByteLength);
    }
    trace.mark("sspeqt_input");

    BitVector ssPEQT_output;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    trace.mark("sspeqt");

    //for ecss phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numElements/prefixes_size;
    BitVector xor_bit;
    std::vector<u64> share_trans_output;
    computeGroupXorAndShareTrans(ssPEQT_output, prefixes_size, xor_bit, share_trans_output);
    trace.mark("xor_share_trans");


    //for ecss phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> ot_res(numOTs);
    runSilentOTReceiver(numOTs, chl, xor_bit, ot_res);
    trace.mark("two_choice_ot");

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
    trace.mark("n_choice_ot");

    //for ecss phase 10
    receiver_output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u64 sum = 0;
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            // u64 real_index = i* dimension + vk_ba[index];
            u64 sum_part = received_messages[index];
            if (vk_ba[index] < prefixes_size) {
                u64 real_index = (i * dimension + j) * prefixes_size + vk_ba[index];
                sum_part += before_ss_peqt[real_index].mData[1];
            }
            sum += sum_part;
        }
        receiver_output[i] = sum;
    }
    trace.mark("output_sum");
    trace.print();
}




void sender_ecips_flat(const std::vector<u64> &a0, const std::vector<u64> &a2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &sender_output)
{
    lp_profile::PhaseTrace trace("sender_ecips_flat", 0);
    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1;
    u32 middle_components = p_norm > 0 ? p_norm - 1 : 0;
    u64 num_rows = a2.size();
    if (a0.size() != num_rows * num_components) {
        throw std::runtime_error("invalid flat ECIPS sender input");
    }
    u32 prefixes_size = inferLpCoordinatePrefixSize(num_rows, numBins, dimension);
    auto cell = [num_components](u64 row, u32 component) {
        return row * static_cast<u64>(num_components) + component;
    };
    trace.count("numRows", num_rows);
    trace.count("prefixes_size", prefixes_size);
    trace.count("dimension", dimension);
    trace.count("p_norm", p_norm);
    trace.count("middle_components", middle_components);

    //for ecips phase 1 : do PS
    //sender as PS's receiver with PI
    std::vector<u64> b0_share_S(num_rows * num_components);
    std::vector<u64> b1_share_S(num_rows * num_components);
    std::vector<u64> b2_share_S(num_rows);

    std::vector<u32> mPi;
    u64 maxElements = lpEcipsPsCorrelationSize(prefixes_size);
    const u32 total_shuffle_columns = 2 * p_norm + 1;
    auto write_share_column = [&](u32 col, u64 row, u64 value) {
        if (col < p_norm) {
            // b0 component 0 is the public endpoint 1 and is not needed after compacting ECIPS.
            b0_share_S[cell(row, col + 1)] = value;
        } else if (col < 2 * p_norm) {
            // b1 component p is the public endpoint 1 and is not needed after compacting ECIPS.
            b1_share_S[cell(row, col - p_norm)] = value;
        } else {
            b2_share_S[row] = value;
        }
    };

    for (u32 col = 0; col < total_shuffle_columns; col += 2) {
        std::vector<block> col_data(num_rows);
        Shuffle2Party shuffle(1, num_rows);
        shuffle.getShareCorrelation(maxElements);
        if (mPi.empty()) mPi = shuffle.mPi;

        coproto::sync_wait(shuffle.run(chl, col_data));

        for (u64 i = 0; i < num_rows; ++i) {
            write_share_column(col, i, unpackLow64(col_data[i]));
            if (col + 1 < total_shuffle_columns) {
                write_share_column(col + 1, i, unpackHigh64(col_data[i]));
            }
        }
    }
    trace.mark("shuffle_ps");

    //for ecips phase 2
    //compute tilde_a0 and tilde_a2
    std::vector<u64> tilde_a0(num_rows * num_components);
    std::vector<u64> tilde_a2(num_rows);

    for (size_t i = 0; i < num_rows; ++i) {
        u32 src = mPi[i];

        // tilde_a0 = b_share + perm(a0)
        for (u32 h = 0; h < num_components; ++h) {
            tilde_a0[cell(i, h)] = b0_share_S[cell(i, h)] + a0[cell(src, h)];
        }

        // tilde_a2 = perm(a2) - b_share
        tilde_a2[i] = a2[src] - b2_share_S[i];
    }
    trace.mark("tilde_build");

    //for ecips phase 3
    //use ssPEQT
    u64 numElements = tilde_a2.size();
    u32 keyBitLength = ssPEQTStatKeyBitLength(numElements);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(numElements, keyByteLength, AllocType::Uninitialized);
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < numElements; i++)
    {
        u64 temp = tilde_a2[i];
        setSSPEQTMatrixRow(ssPEQT_input, i, temp, keyByteLength);
    }
    trace.mark("sspeqt_input");

    BitVector ssPEQT_output;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    trace.mark("sspeqt");

    //for ecips phase 4
    //optimization phase 4
    //replace OR phase with (do xor per 2l bit)
    u64 num_or = numBins * dimension;
    u64 real_prefixes_size = (u64)prefixes_size * 2;
    BitVector xor_bit(num_or);
    std::vector<u64> share_trans_output;
    computeGroupXorAndShareTrans(ssPEQT_output, real_prefixes_size, xor_bit, share_trans_output);
    trace.mark("xor_share_trans");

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
    trace.mark("two_choice_ot");

    //for ecips phase 8
    //get mask
    std::vector<u64> mask0(numOTs * middle_components);
    std::vector<u64> mask1(numOTs * middle_components);
    std::vector<u64> mask2(numOTs);
    auto middle_cell = [middle_components](u64 row, u32 component) {
        return row * static_cast<u64>(middle_components) + component;
    };

    for (u64 i = 0; i < numOTs; ++i) {
        for (u32 h = 0; h < middle_components; ++h) {
            mask0[middle_cell(i, h)] = prng.get<u64>();
            mask1[middle_cell(i, h)] = prng.get<u64>();
        }
        mask2[i] = prng.get<u64>();
    }
    trace.mark("mask_build");


    //for ecips phase 9
    //get l choose one OT's input
    //we  implement the batch l choose one OT

    // Payload = middle a0 (p-1) + middle b1 (p-1) + endpoint/middle scalar.
    // The h=0 and h=p endpoint terms are linear, so they do not enter secure inner product.
    u64 payload_len = 2 * static_cast<u64>(middle_components) + 1;
    u64 k_num_of_ot = (u64)std::ceil(std::log2(real_prefixes_size));
    u64 message_size = real_prefixes_size;
    u64 total_u64_OTs = numOTs * payload_len;

    std::vector<u64> ot_messages(total_u64_OTs * message_size, 0);

    // for 2 * num_components + 1 long vector, we need change LChooseOne OT' input
    for (u64 i = 0; i < numOTs; ++i) {
        for (u64 v = 0; v < real_prefixes_size; ++v) {

            u64 row_idx = i * real_prefixes_size + v;

            // --- Payload ---

            // Part A: middle tilde_a0 + mask0, h = 1..p-1.
            for (u32 h = 0; h < middle_components; ++h) {
                const u32 component = h + 1;
                u64 val = tilde_a0[cell(row_idx, component)] + mask0[middle_cell(i, h)];

                u64 ot_idx = i * payload_len + h;
                ot_messages[ot_idx * message_size + v] = val;

            }

            // Part B: middle b1_share_S + mask1, h = 1..p-1.
            for (u32 h = 0; h < middle_components; ++h) {
                const u32 component = h + 1;
                u64 val = b1_share_S[cell(row_idx, component)] + mask1[middle_cell(i, h)];

                u64 offset = middle_components + h;
                u64 ot_idx = i * payload_len + offset;
                ot_messages[ot_idx * message_size + v] = val;

            }

            // Part C: middle inner-product sender share + endpoint sender share + mask2.
            // endpoint = X^p + Y^p. Sender-side share is b1_share_S[0] + tilde_a0[p].
            u64 ip_val = 0;
            for (u32 h = 0; h < middle_components; ++h) {
                const u32 component = h + 1;
                ip_val += tilde_a0[cell(row_idx, component)] * b1_share_S[cell(row_idx, component)];
            }
            u64 val = ip_val + b1_share_S[cell(row_idx, 0)] + tilde_a0[cell(row_idx, p_norm)] + mask2[i];

            u64 offset = 2 * middle_components;
            u64 ot_idx = i * payload_len + offset;
            ot_messages[ot_idx * message_size + v] = val;
        }
    }
    trace.mark("n_choice_ot_input");

    //L choose one OT
    run_N_Sender(total_u64_OTs, k_num_of_ot, ot_messages, chl, real_prefixes_size);
    trace.mark("n_choice_ot");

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
    u64 vec_len = 2 * middle_components;
    u64 total_oles = num_ip_instances * vec_len;

    // get a_vec (Sender input mask0 || mask1)
    std::vector<u64> a_vec(total_oles);
    u64 ptr = 0;

    for(u64 i = 0; i < num_ip_instances; ++i) {

        for(u32 h = 0; h < middle_components; ++h) {
            a_vec[ptr++] = mask0[middle_cell(i, h)];
        }

        for(u32 h = 0; h < middle_components; ++h) {
            a_vec[ptr++] = mask1[middle_cell(i, h)];
        }
    }
    trace.mark("inner_product_input");

    std::vector<u64> b_vec_dummy;

    if (vec_len != 0) {
        // idx=0, verbose=false, dimension=vec_len, numOLEs=total_oles
        InnerProductSender(0, false, vec_len, total_oles, a_vec, chl, b_vec_dummy);
    }
    trace.mark("inner_product");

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
    trace.mark("output_sum");
    trace.print();


}


void receiver_ecips_flat(const std::vector<u64> &b0, const std::vector<u64> &b1, const std::vector<u64> &b2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &receiver_output){

    lp_profile::PhaseTrace trace("receiver_ecips_flat", 1);
    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1;
    u32 middle_components = p_norm > 0 ? p_norm - 1 : 0;
    u64 num_rows = b2.size();
    if (b0.size() != num_rows * num_components || b1.size() != num_rows * num_components) {
        throw std::runtime_error("invalid flat ECIPS receiver input");
    }
    u32 prefixes_size = inferLpCoordinatePrefixSize(num_rows, numBins, dimension);
    auto cell = [num_components](u64 row, u32 component) {
        return row * static_cast<u64>(num_components) + component;
    };
    trace.count("numRows", num_rows);
    trace.count("prefixes_size", prefixes_size);
    trace.count("dimension", dimension);
    trace.count("p_norm", p_norm);
    trace.count("middle_components", middle_components);

    std::vector<u64> b0_share_R(num_rows * num_components);
    std::vector<u64> b1_share_R(num_rows * num_components);
    std::vector<u64> b2_share_R(num_rows);

    u64 maxElements = lpEcipsPsCorrelationSize(prefixes_size);
    const u32 total_shuffle_columns = 2 * p_norm + 1;
    auto read_input_column = [&](u32 col, u64 row) -> u64 {
        if (col < p_norm) {
            // b0 component 0 is public 1 and handled outside the inner product.
            return b0[cell(row, col + 1)];
        }
        if (col < 2 * p_norm) {
            // b1 component p is public 1 and handled outside the inner product.
            return b1[cell(row, col - p_norm)];
        }
        return b2[row];
    };
    auto write_share_column = [&](u32 col, u64 row, u64 value) {
        if (col < p_norm) {
            b0_share_R[cell(row, col + 1)] = value;
        } else if (col < 2 * p_norm) {
            b1_share_R[cell(row, col - p_norm)] = value;
        } else {
            b2_share_R[row] = value;
        }
    };

    for (u32 col = 0; col < total_shuffle_columns; col += 2) {
        std::vector<block> col_data(num_rows);
        for (u64 i = 0; i < num_rows; ++i) {
            const u64 low = read_input_column(col, i);
            const u64 high = (col + 1 < total_shuffle_columns) ? read_input_column(col + 1, i) : 0;
            col_data[i] = packU64Pair(low, high);
        }

        Shuffle2Party shuffle(0, num_rows);
        shuffle.getShareCorrelation(maxElements);
        coproto::sync_wait(shuffle.run(chl, col_data));

        for (u64 i = 0; i < num_rows; ++i) {
            write_share_column(col, i, unpackLow64(col_data[i]));
            if (col + 1 < total_shuffle_columns) {
                write_share_column(col + 1, i, unpackHigh64(col_data[i]));
            }
        }
    }
    trace.mark("shuffle_ps");


    //for ecips phase 3
    //for ssPEQT
    u64 numElements = b2_share_R.size();
    u32 keyBitLength = ssPEQTStatKeyBitLength(numElements);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(numElements, keyByteLength, AllocType::Uninitialized);
    for (u64 i = 0; i < numElements; i++)
    {
        u64 temp = b2_share_R[i];
        setSSPEQTMatrixRow(ssPEQT_input, i, temp, keyByteLength);
    }
    trace.mark("sspeqt_input");

    BitVector ssPEQT_output;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);
    trace.mark("sspeqt");


    //for ecips phase 4
    //optimization phase 4
    //replace OR phase with (do xor per l bit)
    u64 num_or = numBins * dimension;
    BitVector xor_bit(num_or);
    u64 real_prefixes_size = prefixes_size * 2;
    std::vector<u64> share_trans_output;
    computeGroupXorAndShareTrans(ssPEQT_output, real_prefixes_size, xor_bit, share_trans_output);
    trace.mark("xor_share_trans");

    //for ecips phase 6,7
    //use TwoChooseOne OT, we use silent OT from libOTe
    u64 numOTs = num_or;
    std::vector<block> ot_res(numOTs);
    runSilentOTReceiver(numOTs, chl, xor_bit, ot_res);
    trace.mark("two_choice_ot");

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

    u64 payload_len = 2 * static_cast<u64>(middle_components) + 1;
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
    trace.mark("n_choice_ot_choice");

    std::vector<u64> received_payloads;
    run_N_Receiver(total_u64_OTs, k_bits, ot_choices, received_payloads, chl, real_prefixes_size);
    trace.mark("n_choice_ot");

    //use one bit to keep connect
    // char sync_sig = 1;
    // coproto::sync_wait(chl.send(sync_sig));
    // coproto::sync_wait(chl.flush());
    // coproto::sync_wait(chl.recv(sync_sig));


    //for ecips phase 10
    //use OT base secure inner product

    u64 num_ip_instances = numOTs;
    u64 vec_len = 2 * middle_components;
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
        for(u32 h = 0; h < middle_components; ++h) {
            const u32 component = h + 1;
            x_vec[ptr++] = b1_share_R[cell(row_idx, component)];
        }
        // b^R0
        for(u32 h = 0; h < middle_components; ++h) {
            const u32 component = h + 1;
            x_vec[ptr++] = b0_share_R[cell(row_idx, component)];
        }
    }
    trace.mark("inner_product_input");

    std::vector<u64> h_k_vec(num_ip_instances, 0);

    if (vec_len != 0) {
        InnerProductReceiver(1, false, vec_len, total_oles, x_vec, chl, h_k_vec);
    }
    trace.mark("inner_product");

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

            for (u32 h = 0; h < middle_components; ++h) {
                const u32 component = h + 1;
                const u64 x_h = received_payloads[i * payload_len + h];
                const u64 y_h = received_payloads[i * payload_len + middle_components + h];
                term1 += b0_share_R[cell(row_idx, component)] * b1_share_R[cell(row_idx, component)];
                term2 += x_h * b1_share_R[cell(row_idx, component)];
                term3 += y_h * b0_share_R[cell(row_idx, component)];
            }

            u64 endpoint_receiver_share = b1_share_R[cell(row_idx, 0)] + b0_share_R[cell(row_idx, p_norm)];
            u64 term4 = received_payloads[i * payload_len + 2 * middle_components];
            u64 term5 = h_k_vec[i];

            current_bin_total += (endpoint_receiver_share + term1 + term2 + term3 + term4 - term5);
        }

        receiver_output[u] = current_bin_total;
    }
    trace.mark("output_sum");
    trace.print();

}

void sender_ecips(const std::vector<std::vector<u64>> &a0, const std::vector<u64> &a2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &sender_output)
{
    const u32 num_components = p_norm + 1;
    std::vector<u64> flat_a0;
    flat_a0.reserve(a0.size() * static_cast<u64>(num_components));
    for (const auto &row : a0) {
        if (row.size() != num_components) {
            throw std::runtime_error("invalid ECIPS sender row size");
        }
        flat_a0.insert(flat_a0.end(), row.begin(), row.end());
    }
    sender_ecips_flat(flat_a0, a2, numBins, delta, dimension, p_norm, chl, sender_output);
}

void receiver_ecips(const std::vector<std::vector<u64>> &b0, const std::vector<std::vector<u64>> &b1, const std::vector<u64> &b2, u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &receiver_output)
{
    const u32 num_components = p_norm + 1;
    std::vector<u64> flat_b0;
    std::vector<u64> flat_b1;
    flat_b0.reserve(b0.size() * static_cast<u64>(num_components));
    flat_b1.reserve(b1.size() * static_cast<u64>(num_components));

    for (const auto &row : b0) {
        if (row.size() != num_components) {
            throw std::runtime_error("invalid ECIPS receiver b0 row size");
        }
        flat_b0.insert(flat_b0.end(), row.begin(), row.end());
    }

    for (const auto &row : b1) {
        if (row.size() != num_components) {
            throw std::runtime_error("invalid ECIPS receiver b1 row size");
        }
        flat_b1.insert(flat_b1.end(), row.begin(), row.end());
    }

    receiver_ecips_flat(flat_b0, flat_b1, b2, numBins, delta, dimension, p_norm, chl, receiver_output);
}
