#include "dIDG/tool.h"

using namespace osuCrypto;
namespace cp = coproto;


void RunIdealECSS(u32 numElements, u32 dimension, const std::vector<std::vector<block>>& structure_ref, 
                  const std::vector<block>& input_A, const std::vector<block>& input_B, 
                  std::vector<block>& out_share_A, std::vector<block>& out_share_B)
{
    if (input_A.size() != input_B.size()) {
        throw std::runtime_error("Ideal ECSS: Input vector sizes do not match!");
    }

    out_share_A.resize(numElements);
    out_share_B.resize(numElements);

    PRNG prng(sysRandomSeed());
    u64 flat_index = 0;

    for (u64 i = 0; i < numElements; i++)
    {
        u64 current_sum = 0; 

        for (u64 k = 0; k < dimension; k++)
        {
            u64 index = i * dimension + k;
            
            u64 l = structure_ref[index].size(); 

            // -------------------------------------------------
            // Logic from Fig 11: Equality Conditional Sum
            // -------------------------------------------------
            
            // 1. Define E_k (Find matches)
            std::vector<u64> E_k;
            for (u64 v = 0; v < l; v++) {
                if (input_A[flat_index + v].mData[0] == input_B[flat_index + v].mData[0]) { 
                    E_k.push_back(v);
                }
            }

            // 2. Determine v*
            u64 v_star = 0;
            if (E_k.empty()) {
                // If E_k is empty, v* <- [l] (Random pick)
                if (l > 0) v_star = prng.get<u64>() % l;
            } else {
                // Else v* := XOR sum of indices
                v_star = 0;
                for (u64 idx : E_k) {
                    v_star ^= idx;
                }
                if (v_star >= l) v_star = 0; 
            }

            if (l > 0) { 
                u64 a0 = input_A[flat_index + v_star].mData[1];
                u64 b0 = input_B[flat_index + v_star].mData[1];
                current_sum = current_sum + a0 + b0;
            }

            flat_index += l;
        }

        // 4. Share the Sum (o_s, o_r)
        u64 o_s = prng.get<u64>();     // Sample o_s
        u64 o_r = current_sum - o_s;     // Compute o_r

        out_share_A[i] = block(0, o_s);
        out_share_B[i] = block(0, o_r);
    }
}
