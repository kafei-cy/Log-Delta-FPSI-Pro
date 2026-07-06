#include "secure_and/secure_and.h"

using namespace osuCrypto;
namespace cp = coproto;


void runSecureAndSender(u64 n, u64 numBins, Socket &chl, BitVector &input, BitVector &output)
{
    PRNG prng(sysRandomSeed());
    u64 single_and_need_rots = (n - 1);
    u64 numOTs = numBins * single_and_need_rots;

    // --- Sender role in ROT ---
    SilentOtExtSender sender;
    sender.configure(numOTs);
    std::vector<std::array<block, 2>> messages(numOTs);
    auto send_task = sender.silentSend(messages, prng, chl);
    cp::sync_wait(send_task);

    // --- Receiver role in ROT ---
    SilentOtExtReceiver recver;
    recver.configure(numOTs);
    std::vector<block> received_messages(numOTs);
    BitVector random_choices(numOTs); 
    auto recv_task = recver.silentReceive(random_choices, received_messages, prng, chl, OTType::Random);
    cp::sync_wait(recv_task);

    std::vector<u8> curr_bits(input.size());
    for(size_t i=0; i<input.size(); ++i){
        curr_bits[i] = input[i];
    }
    
    // The global OT counter records which ROT is used
    u64 ot_idx = 0; 
    
    // current num of bit (original num is n)
    u64 current_n = n;

    // start loop
    while (current_n > 1)
    {
        u64 pairs = current_n / 2;
        u64 is_odd = current_n % 2;
        u64 next_n = pairs + is_odd;
        
        std::vector<u8> next_bits(numBins * next_n);

        for (u64 p = 0; p < numBins; p++)
        {
            for (u64 i = 0; i < pairs; i++)
            {
                // --- prepare input---
                // Calculate the starting position of the current layer in this bin
                u64 base = p * current_n;
                u8 b1 = curr_bits[base + 2 * i];     
                u8 b2 = curr_bits[base + 2 * i + 1]; 

                // ============================================
                // PART A: P0 as the Sender in the protocol (utilizing ROT Sender data)
                // ============================================
                
                // 1. Take out the two message of the ROT
                u8 k0 = messages[ot_idx][0].mData[0] & 1;
                u8 k1 = messages[ot_idx][1].mData[0] & 1;

                u8 receive_delta;
                cp::sync_wait(chl.recv(receive_delta));

                if (receive_delta == 1) {
                    std::swap(k0, k1);
                }
                
                u8 send_delta_ba = k0 ^ k1 ^ b1;
                cp::sync_wait(chl.send(send_delta_ba));
                
                u8 r0 = k0; 

                u8 rot_choice = random_choices[ot_idx];     // e0
                u8 rot_key    = received_messages[ot_idx].mData[0] & 1; // c0

                u8 my_delta = b2 ^ rot_choice;
                cp::sync_wait(chl.send(my_delta));

                u8 recv_corr_msg;
                cp::sync_wait(chl.recv(recv_corr_msg));

                u8 val_from_ot = rot_key;
                if (b2 == 1) {
                    val_from_ot ^= recv_corr_msg;
                }

                u8 res = val_from_ot ^ (b1 & b2) ^ r0;
                
                next_bits[p * next_n + i] = res;

                ot_idx++;
            }

            if (is_odd) {
                next_bits[p * next_n + pairs] = curr_bits[p * current_n + (current_n - 1)];
            }
        }

        curr_bits = next_bits;
        current_n = next_n;
    }

    output.resize(numBins);
    for(u64 p=0; p<numBins; ++p) {
        output[p] = curr_bits[p];
    }
}


void runSecureAndReceiver(u64 n, u64 numBins, Socket &chl, BitVector &input, BitVector &output)
{
    //ROT generate as receiver
    PRNG prng(sysRandomSeed());
    u64 single_and_need_rots = n - 1;
    u64 numOTs = numBins * single_and_need_rots;
    SilentOtExtReceiver recver;
    recver.configure(numOTs);

    std::vector<block> received_messages(numOTs);
    BitVector random_choices(numOTs); // Choices will be generated internally by the protocol

    auto recv_task = recver.silentReceive(random_choices, received_messages, prng, chl, OTType::Random);
    cp::sync_wait(recv_task);


    //ROT generate as sender
    SilentOtExtSender sender;
    sender.configure(numOTs);

    std::vector<std::array<block, 2>> messages(numOTs);

    auto send_task = sender.silentSend(messages, prng, chl);
    cp::sync_wait(send_task);

    //for secure and
    std::vector<u8> curr_bits(input.size());
    for(size_t i=0; i<input.size(); ++i){
        curr_bits[i] = input[i];
    }

    u64 ot_idx = 0; 
    u64 current_n = n;

    while (current_n > 1)
    {
        u64 pairs = current_n / 2;
        u64 is_odd = current_n % 2;
        u64 next_n = pairs + is_odd;
        
        std::vector<u8> next_bits(numBins * next_n);

        for (u64 p = 0; p < numBins; p++)
        {
            for (u64 i = 0; i < pairs; i++)
            {
                u64 base = p * current_n;
                u8 b1 = curr_bits[base + 2 * i];    
                u8 b2 = curr_bits[base + 2 * i + 1]; 

                u8 rot_choice = random_choices[ot_idx];     
                u8 rot_key    = received_messages[ot_idx].mData[0] & 1; 

                u8 my_delta = b2 ^ rot_choice;
                cp::sync_wait(chl.send(my_delta));

                u8 recv_corr_msg;
                cp::sync_wait(chl.recv(recv_corr_msg));

                u8 c1 = rot_key;
                if (b2 == 1) {
                    c1 ^= recv_corr_msg;
                }

                u8 k0 = messages[ot_idx][0].mData[0] & 1;
                u8 k1 = messages[ot_idx][1].mData[0] & 1;

                u8 receive_delta;
                cp::sync_wait(chl.recv(receive_delta));

                if (receive_delta == 1) {
                    std::swap(k0, k1);
                }

                u8 send_delta_pie = k0 ^ k1 ^ b1;
                cp::sync_wait(chl.send(send_delta_pie));

                u8 r1 = k0;

                u8 res = c1 ^ (b1 & b2) ^ r1;
                
                next_bits[p * next_n + i] = res;

                ot_idx++; 
            }

            if (is_odd) {
                next_bits[p * next_n + pairs] = curr_bits[p * current_n + (current_n - 1)];
            }
        }

        curr_bits = next_bits;
        current_n = next_n;
    }

    output.resize(numBins);
    for(u64 p=0; p<numBins; ++p) {
        output[p] = curr_bits[p];
    }

}
