#pragma once

#include "common/define.h"
#include "common/global.h"
#include "prefix_operation/prefix_operation_u64.h"

namespace log_delta::apart_l_infty {

constexpr u64 kEmptyBinTip = 0xFFFFFFFFFFFFFFFF;

inline u32 prefixSize(u32 delta)
{
    // Legacy full prefix path: lengths 0..floor(log2(2 * delta + 1)).
    // ECS protocols still depend on this full slot semantics.
    return static_cast<u32>(std::floor(std::log2(2 * delta + 1)) + 1);
}

inline u32 prefixSizeSparse(u32 delta)
{
    // FPSI-style sparse prefix path, used only by protocols that have been
    // checked against sparse slot semantics.
    return prefix_sparse_size(delta);
}

inline void fillSenderEcsInput(const std::vector<block> &sender_rukv, std::vector<block> &ecs_input)
{
    ecs_input.resize(sender_rukv.size());
    for (u64 i = 0; i < sender_rukv.size(); ++i)
    {
        u64 value = sender_rukv[i].mData[0];
        ecs_input[i] = block(value, value);
    }
}

inline void fillReceiverEcsInput(const std::vector<block> &receiver_rukv,
                                 u32 numBins,
                                 u32 dimension,
                                 u32 prefixes_size,
                                 std::vector<block> &ecs_input)
{
    ecs_input.resize(static_cast<u64>(numBins) * dimension * prefixes_size);
    for (u64 i = 0; i < numBins; ++i)
    {
        for (u64 k = 0; k < dimension; ++k)
        {
            const u64 value = receiver_rukv[i * dimension + k].mData[0];
            const block repeated(0, value);
            auto begin = ecs_input.begin() + (i * dimension + k) * prefixes_size;
            std::fill_n(begin, prefixes_size, repeated);
        }
    }
}

inline void setMatrixU64Row(mMatrix<u8> &matrix, u64 row, u64 value)
{
    std::memcpy(matrix.data() + row * sizeof(u64), &value, sizeof(u64));
}

inline void bitVectorToU8(const BitVector &bits, u64 size, std::vector<u8> &out)
{
    out.resize(size);
    for (u64 i = 0; i < size; ++i)
    {
        out[i] = static_cast<u8>(bits[i] & 1);
    }
}

inline void shuffledU8ToChoiceBits(const std::vector<u8> &ps_output, BitVector &choices)
{
    choices.resize(ps_output.size());
    for (u64 i = 0; i < ps_output.size(); ++i)
    {
        choices[i] = ps_output[i] & 1;
    }
}

inline void fillQStar(const std::vector<u64> &cuckoo_item_index,
                      const std::vector<u64> &input,
                      u32 dimension,
                      std::vector<u64> &q_star)
{
    q_star.assign(cuckoo_item_index.size(), 0);
    for (u64 i = 0; i < cuckoo_item_index.size(); ++i)
    {
        u64 raw_idx = cuckoo_item_index[i];
        if (raw_idx != kEmptyBinTip)
        {
            q_star[i] = input[raw_idx * dimension];
        }
    }
}

inline void fillSwappedFinalOtMessages(const std::vector<u8> &after_pi_vec,
                                       const std::vector<u8> &ps_output,
                                       const std::vector<u64> &after_pi_q,
                                       const block &abort_block,
                                       std::vector<block> &m0_vec,
                                       std::vector<block> &m1_vec)
{
    const u64 numOTs = after_pi_q.size();
    m0_vec.resize(numOTs);
    m1_vec.resize(numOTs);
    for (u64 i = 0; i < numOTs; ++i)
    {
        const block value(0, after_pi_q[i]);
        const bool swap = ((after_pi_vec[i] ^ ps_output[i]) & 1) != 0;
        m0_vec[i] = swap ? value : abort_block;
        m1_vec[i] = swap ? abort_block : value;
    }
}

inline void fillDirectFinalOtMessages(const std::vector<u64> &after_pi_q,
                                      const block &abort_block,
                                      std::vector<block> &m0_vec,
                                      std::vector<block> &m1_vec)
{
    const u64 numOTs = after_pi_q.size();
    m0_vec.resize(numOTs);
    m1_vec.resize(numOTs);
    for (u64 i = 0; i < numOTs; ++i)
    {
        m0_vec[i] = abort_block;
        m1_vec[i] = block(0, after_pi_q[i]);
    }
}

inline void copyBlockLow64ToOutput(const std::vector<block> &output_block, std::vector<u64> &output)
{
    output.resize(output_block.size());
    for (u64 i = 0; i < output_block.size(); ++i)
    {
        output[i] = output_block[i].mData[0];
    }
}

inline void fillAndInputFromPeqt(const BitVector &peqt_output,
                                 u32 numBins,
                                 u32 dimension,
                                 u32 prefixes_size,
                                 u32 dimension_byte_len,
                                 mMatrix<u8> &and_input)
{
    for (u64 i = 0; i < numBins; ++i)
    {
        u8 *row = and_input.data() + i * dimension_byte_len;
        std::memset(row, 0, dimension_byte_len);

        for (u64 j = 0; j < dimension; ++j)
        {
            u8 parity = 0;
            for (u64 p = 0; p < prefixes_size; ++p)
            {
                u64 index = i * dimension * prefixes_size + j * prefixes_size + p;
                parity ^= static_cast<u8>(peqt_output[index] & 1);
            }

            if (parity != 0)
            {
                row[j >> 3] |= static_cast<u8>(1u << (j & 7));
            }
        }
    }
}

} // namespace log_delta::apart_l_infty
