#include "ot/simple_silent_ot.h"

using namespace osuCrypto;
namespace cp = coproto;


void runSilentOTSender(u64 numOTs, Socket &sock, const std::vector<block> &m0_vec, const std::vector<block> &m1_vec)
{
    //ROT generate
    PRNG prng(sysRandomSeed());
    SilentOtExtSender sender;
    sender.configure(numOTs);

    std::vector<std::array<block, 2>> messages(numOTs);

    auto send_task = sender.silentSend(messages, prng, sock);
    cp::sync_wait(send_task);

    //online operation
    BitVector xor_choice(numOTs);
    cp::sync_wait(sock.recv(xor_choice));

    std::vector<block> masked_messages(numOTs * 2);

    for (u32 i = 0; i < numOTs; i++)
    {
        block masked0;
        block masked1;
        if (xor_choice[i] == 0)
        {
            masked0 = m0_vec[i] ^ messages[i][0];
            masked1 = m1_vec[i] ^ messages[i][1];
        }else{
            masked0 = m0_vec[i] ^ messages[i][1];
            masked1 = m1_vec[i] ^ messages[i][0];
        }
        masked_messages[i * 2] = masked0;
        masked_messages[i * 2 + 1] = masked1;
    }
    
    cp::sync_wait(sock.send(masked_messages));


}


void runSilentOTReceiver(u64 numOTs, Socket &sock, const BitVector &real_choice_vec, std::vector<block> &output_vec)
{
    //ROT generate
    PRNG prng(sysRandomSeed());
    SilentOtExtReceiver recver;
    recver.configure(numOTs);

    std::vector<block> received_messages(numOTs);
    BitVector random_choices(numOTs); // Choices will be generated internally by the protocol

    auto recv_task = recver.silentReceive(random_choices, received_messages, prng, sock, OTType::Random);
    cp::sync_wait(recv_task);

    //online operation
    //compute random choice xor real choice
    BitVector xor_choice(numOTs);

    for (u32 i = 0; i < numOTs; i++)
    {
        xor_choice[i] = real_choice_vec[i] ^ random_choices[i];
    }

    cp::sync_wait(sock.send(xor_choice));

    std::vector<block> masked_messages(numOTs * 2);
    cp::sync_wait(sock.recv(masked_messages));

    output_vec.resize(numOTs);
    for (u32 i = 0; i < numOTs; i++)
    {
        if (real_choice_vec[i] == 0)
        {
            output_vec[i] = masked_messages[i * 2] ^ received_messages[i];
        }else{
            output_vec[i] = masked_messages[i * 2 + 1] ^ received_messages[i];
        }
        
    }
}
