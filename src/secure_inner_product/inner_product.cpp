#include "secure_inner_product/inner_product.h"


using namespace osuCrypto;
namespace cp = coproto;

void OLESender(bool verbose, const std::vector<u64>& a_vec, Socket &sock, std::vector<u64>& b_vec)
{
    PRNG prng(sysRandomSeed());

    //silent random OT generate
    SilentOtExtSender sender;
    sender.mDebug = verbose;

    const u64 numOLEs = a_vec.size();
    const u64 totalOTs = numOLEs * 64;

    // std::cout << "Sender (P0): Configuring for " << totalOTs << " Silent Random OTs.\n";
    sender.configure(totalOTs);

    //as (a_i, b_i)
    std::vector<std::array<block, 2>> random_messages(totalOTs);

    // std::cout << "Sender (P0): Starting silentSend protocol...\n";
    auto send_task = sender.silentSend(random_messages, prng, sock);
    coproto::sync_wait(send_task);
    // std::cout << "Sender (P0): silentSend protocol finished.\n";

    //for OLE
    BitVector xor_choices(totalOTs);
    std::vector<u64> a_delta(totalOTs);
    coproto::sync_wait(sock.recv(xor_choices));

    for (u64 j = 0; j < numOLEs; ++j) 
    {
        u64 a_sum = 0;
        for (u64 i = 0; i < 64; i++)
        {
            u64 index = j * 64 + i;
            if (xor_choices[index] == 1)
            {
                block temp = random_messages[index][0];
                random_messages[index][0] = random_messages[index][1];
                random_messages[index][1] = temp;
            }

            a_sum += random_messages[index][0].mData[0];
            a_delta[index] = random_messages[index][0].mData[0] + random_messages[index][1].mData[0] + (a_vec[j] << i);
        }

        b_vec[j] = a_sum;
    }

    coproto::sync_wait(sock.send(a_delta));



}


void OLEReceiver(bool verbose, const std::vector<u64>& x_vec, Socket &sock, std::vector<u64>& y_vec) 
{

    PRNG prng(sysRandomSeed());

    //silent random OT generate
    SilentOtExtReceiver receiver;
    receiver.mDebug = verbose;

    const u64 numOLEs = x_vec.size();
    const u64 totalOTs = numOLEs * 64;

    // std::cout << "Receiver (P1): Configuring for " << totalOTs << " Silent Random OTs.\n";
    receiver.configure(totalOTs);

    std::vector<block> random_received_messages(totalOTs);
    BitVector random_choices(totalOTs); // Choices will be generated internally by the protocol

    // std::cout << "Receiver (P1): Starting silentReceive protocol...\n";
    auto recv_task = receiver.silentReceive(random_choices, random_received_messages, prng, sock, OTType::Random);
    coproto::sync_wait(recv_task);
    // std::cout << "Receiver (P1): silentReceive protocol finished.\n";

    //for OLE, choose the real bit (Bit decomposition)
    BitVector real_choices(totalOTs);
    for (u64 j = 0; j < numOLEs; ++j) {
        for (u64 i = 0; i < 64; ++i) {
            real_choices[j * 64 + i] = (x_vec[j] >> i) & 1;
        }
    }

    //for ROT to OT, use real_bit xor random_bit
    BitVector xor_choices(totalOTs);
    for (u64 j = 0; j < totalOTs; ++j) {
        xor_choices[j] = random_choices[j] ^ real_choices[j];
    }

    coproto::sync_wait(sock.send(xor_choices));

    std::vector<u64> a_delta(totalOTs);

    coproto::sync_wait(sock.recv(a_delta));

    std::vector<u64> changed_message(totalOTs);
    for (u64 j = 0; j < numOLEs; j++)
    {
        u64 result = 0;
        for (u64 i = 0; i < 64; i++)
        {
            u64 index = j * 64 + i;
            if (real_choices[index] == 1)
            {
                changed_message[index] = a_delta[index] - random_received_messages[index].mData[0]; 
            }else{
                changed_message[index] = random_received_messages[index].mData[0];
            }
            
            result += changed_message[index];
        }

        y_vec[j] = result;
    }


}



void InnerProductSender(u32 idx, bool verbose, u64 dimension, u64 numOLEs, const std::vector<u64>& a_vec, Socket &sock, std::vector<u64>& b_vec){

    b_vec.resize(numOLEs);
    OLESender(verbose, a_vec, sock, b_vec);

    u64 num_vector = numOLEs/dimension;
    std::vector<u64> b_sum(num_vector);
    for (u64 j = 0; j < num_vector; j++)
    {
        b_sum[j] = 0;
        for (u64 i = 0; i < dimension; i++)
        {
            u64 index = j * dimension + i;
            b_sum[j] += b_vec[index];
        }

    }

    coproto::sync_wait(sock.send(b_sum));

}

void InnerProductReceiver(u32 idx, bool verbose, u64 dimension, u64 numOLEs, const std::vector<u64>& x_vec, Socket &sock, std::vector<u64> &inner_product){

    std::vector<u64> y_vec(numOLEs);
    OLEReceiver(verbose, x_vec, sock, y_vec);

    u64 num_vector = numOLEs/dimension;
    std::vector<u64> y_sum(num_vector);
    for (u64 j = 0; j < num_vector; j++)
    {
        y_sum[j] = 0;
        for (u64 i = 0; i < dimension; i++)
        {
            u64 index = j * dimension + i;
            y_sum[j] += y_vec[index];
        }

    }
    

    std::vector<u64> b_sum(num_vector);
    coproto::sync_wait(sock.recv(b_sum));

    for (u64 i = 0; i < num_vector; i++)
    {
        inner_product[i] = y_sum[i] - b_sum[i];
    }

}