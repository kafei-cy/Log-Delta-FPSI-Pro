#include "peqt/ddh_peqt.h"

using namespace oc;

void genPermutation(u32 size, std::vector<u32> &pi)
{
    pi.resize(size);
    for (size_t i = 0; i < pi.size(); ++i){
        pi[i] = i;
    }
    std::shuffle(pi.begin(), pi.end(), global_built_in_prg);
    return;
}


void SendEC25519Points(Socket &chl, std::vector<EC25519Point> &vecA, u32 numThreads)
{
    u32 size = vecA.size();
    std::vector<u8> buffer(32 * size);

    for(auto i = 0; i < size; i++) {
        memcpy(buffer.data() + i * 32, vecA[i].px, 32);
    }
    coproto::sync_wait(chl.send(buffer));
}

void ReceiveEC25519Points(Socket &chl, std::vector<EC25519Point> &vecA, u32 numThreads)
{
    u32 size = vecA.size();
    std::vector<u8> buffer(32 * size);
    coproto::sync_wait(chl.recv(buffer));

    for(u32 i = 0; i < size; ++i)
    {
        memcpy(vecA[i].px, buffer.data() + i * 32, 32);
    }
}


void runDdhPeqtSender(u64 numPEQTs, Socket &chl, std::vector<block>& sender_inputs)
{

    PRNG prng(sysRandomSeed());

    //DDH
    std::vector<EC25519Point> vec_Hash_X(numPEQTs);
    std::vector<EC25519Point> vec_Fk1_X(numPEQTs);

    // generate key a
    std::vector<u8> keyA(32);
    prng.get(keyA.data(), keyA.size());

    // H(x[i])^a
    for(u32 i = 0; i < numPEQTs; ++i){
        Hash::BlockToBytes(sender_inputs[i], vec_Hash_X[i].px, 32);
        x25519_scalar_mulx(vec_Fk1_X[i].px, keyA.data(), vec_Hash_X[i].px);
    }

    // send H(x[i])^a to receiver
    SendEC25519Points(chl, vec_Fk1_X);

    // recv H(y[i])^b from receiver
    std::vector<EC25519Point> vec_Fk2_Y(numPEQTs);
    ReceiveEC25519Points(chl, vec_Fk2_Y);

    std::vector<EC25519Point> vec_Fk2k1_Y(numPEQTs);
    std::vector<block> vec_hash_Fk2k1Y(numPEQTs);

    for(u32 i = 0; i < numPEQTs; ++i){
        //compute H(y[i])^b^a
        x25519_scalar_mulx(vec_Fk2k1_Y[i].px, keyA.data(), vec_Fk2_Y[i].px);

        std::vector<u8> outbBytes(32);
        //compute H(H(y[i])^b^a)
        memcpy(outbBytes.data(), vec_Fk2k1_Y[i].px, 32);

        vec_hash_Fk2k1Y[i] = Hash::BytesToBlock(outbBytes);
    }

    //send Hash(pi(H(Y)^k1^k2)) to recv
    coproto::sync_wait(chl.send(vec_hash_Fk2k1Y));

}


void runDdhPeqtReceiver(u64 numPEQTs, Socket &chl, std::vector<block> &receiver_inputs, BitVector &receiver_outputs)
{

    PRNG prng(sysRandomSeed());

    std::vector<EC25519Point> vec_Hash_Y(numPEQTs);
    std::vector<EC25519Point> vec_Fk2_Y(numPEQTs);

    // generate key b
    std::vector<u8> keyB(32);
    prng.get(keyB.data(), keyB.size());

    // H(y[i])^b
    //#pragma omp parallel for num_threads(numThreads)
    for(u32 i = 0; i < numPEQTs; ++i){
        Hash::BlockToBytes(receiver_inputs[i], vec_Hash_Y[i].px, 32);
        x25519_scalar_mulx(vec_Fk2_Y[i].px, keyB.data(), vec_Hash_Y[i].px);
    }




    //recv Fk1_x from sender
    std::vector<EC25519Point> vec_Fk1_X(numPEQTs);
    ReceiveEC25519Points(chl, vec_Fk1_X);

    //send Fk2_y to sender
    SendEC25519Points(chl, vec_Fk2_Y);

    std::vector<EC25519Point> vec_Fk1k2_X(numPEQTs);
    std::vector<block> vec_hash_Fk1k2X(numPEQTs);

    for(u32 i = 0; i < numPEQTs; ++i){
        x25519_scalar_mulx(vec_Fk1k2_X[i].px, keyB.data(), vec_Fk1_X[i].px);

        std::vector<u8> outbBytes(32);
        memcpy(outbBytes.data(), vec_Fk1k2_X[i].px, 32);
        vec_hash_Fk1k2X[i] = Hash::BytesToBlock(outbBytes);
    }

    //receive from sender
    std::vector<block> vec_hash_Fk2k1Y(numPEQTs);
    coproto::sync_wait(chl.recv(vec_hash_Fk2k1Y));

    for (u64 i = 0; i < numPEQTs; i++)
    {
        if (vec_hash_Fk1k2X[i] == vec_hash_Fk2k1Y[i])
        {
            receiver_outputs[i] = 1;
        }else{
            receiver_outputs[i] = 0;
        }
        
    }
    
}