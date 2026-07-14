#include "ot/l_choose_one_ot.h"


using namespace osuCrypto;
namespace cp = coproto;

void run_N_Sender(u64 numOTs, u64 k, const std::vector<u64> &messages, Socket &chl, u64 real_message_size) 
{
    PRNG prng(sysRandomSeed());

    u64 totalOTs = numOTs * k; 
    u64 number_of_choice = (1ULL << k);

    if (real_message_size == 0 || real_message_size > number_of_choice) {
        throw std::runtime_error("run_N_Sender: invalid real message size");
    }
    u64 number_of_message = numOTs * real_message_size;
    if (messages.size() != number_of_message) {
        throw std::runtime_error("run_N_Sender: messages size mismatch");
    }

    // 1. Perform Silent OT Extension (Sender)
    SilentOtExtSender sender;
    sender.configure(totalOTs);
    std::vector<std::array<block, 2>> random_messages(totalOTs);
    
    auto rot_task = sender.silentSend(random_messages, prng, chl);
    cp::sync_wait(rot_task);

    // 2. Receive correction bits
    BitVector xor_choices(totalOTs);
    cp::sync_wait(chl.recv(xor_choices));

    // Apply correction (swap if needed)
    for (u64 i = 0; i < totalOTs; i++)
    {
        if (xor_choices[i] == 1)
        {
            std::swap(random_messages[i][0], random_messages[i][1]);
        }
    }

    // 3. Produce keys only for the real N choices. The k-bit base OT still
    // spans 2^k choices, but dummy/padded choices do not need payloads.
    u64 bytesLength = sizeof(u64) * k;
    std::vector<uint8_t> data_for_hash(bytesLength);
    std::vector<u64> every_send_message(number_of_message);
    for (u64 j = 0; j < numOTs; ++j)
    {
        for (u64 i = 0; i < real_message_size; ++i)
        {
            for (u64 t = 0; t < k; ++t)
            {
                u8 choice_bit = (i >> t) & 1;
                u64 base_ot_idx = j * k + t;
                u64 source_random_data = random_messages[base_ot_idx][choice_bit].mData[0];
                
                memcpy(data_for_hash.data() + sizeof(u64) * t,  &source_random_data, sizeof(u64));
            }

            block temp = Hash::BytesToBlock(data_for_hash.data(), bytesLength);
            u64 index = j * real_message_size + i;
            every_send_message[index] = messages[index] ^ temp.mData[0];
        }
    }

    cp::sync_wait(chl.send(every_send_message));
    cp::sync_wait(chl.flush());
}


void run_N_Receiver(u64 numOTs, u64 k, const std::vector<u64> &choices, std::vector<u64> &received_messages, Socket &chl, u64 real_message_size)
{
    PRNG prng(sysRandomSeed());
    received_messages.resize(numOTs);

    u64 totalOTs = numOTs * k;
    u64 number_of_choice = (1ULL << k);

    if (real_message_size == 0 || real_message_size > number_of_choice) {
        throw std::runtime_error("run_N_Receiver: invalid real message size");
    }
    if (choices.size() != numOTs) {
        throw std::runtime_error("run_N_Receiver: choices size mismatch");
    }

    // 1. Perform Silent OT Extension (Receiver)
    SilentOtExtReceiver receiver;
    receiver.configure(totalOTs);
    std::vector<block> random_received_messages(totalOTs);
    BitVector random_choices(totalOTs); // Internal random choices
    
    auto rot_task = receiver.silentReceive(random_choices, random_received_messages, prng, chl, OTType::Random);
    cp::sync_wait(rot_task);

    // 2. Compute Correction Bits
    BitVector real_choices(totalOTs);
    for (u64 j = 0; j < numOTs; ++j)
    {
        u64 choice = choices[j];
        if (choice >= number_of_choice) {
            throw std::runtime_error("run_N_Receiver: choice out of padded message range");
        }
        for (u64 i = 0; i < k; ++i)
        {
            real_choices[j * k + i] = (choice >> i) & 1;
        }
    }

    BitVector xor_choices = random_choices ^ real_choices;
    cp::sync_wait(chl.send(xor_choices));

    // 3. Reconstruct Keys
    std::vector<u64> random_received_message_hash(numOTs);
    u64 bytesLength = sizeof(u64) * k;
    std::vector<uint8_t> data_for_hash(bytesLength);
    for (u64 j = 0; j < numOTs; ++j)
    {
        for (u64 t = 0; t < k; ++t)
        {
            u64 base_ot_idx = j * k + t;
            u64 source_random_data = random_received_messages[base_ot_idx].mData[0];
            memcpy(data_for_hash.data() + sizeof(u64) * t,  &source_random_data, sizeof(u64));
        }

        block temp = Hash::BytesToBlock(data_for_hash.data(), bytesLength);
        random_received_message_hash[j] = temp.mData[0];
    }    

    // 4. Receive and decrypt real choices. Padded choices are dummy outputs:
    // upper layers should not use their payload, and this avoids sending them.
    u64 number_of_message = numOTs * real_message_size;
    std::vector<u64> every_send_message(number_of_message);
    cp::sync_wait(chl.recv(every_send_message));

    for (u64 j = 0; j < numOTs; ++j)
    {
        u64 choice = choices[j];
        if (choice < real_message_size) {
            u64 cipher = every_send_message[j * real_message_size + choice];
            received_messages[j] = cipher ^ random_received_message_hash[j];
        } else {
            received_messages[j] = prng.get<u64>();
        }
    }
}
