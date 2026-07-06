#include "opprf/opprf.h"

using namespace osuCrypto;
namespace cp = coproto;

//oprf + okvs = opprf
void opprfSend(std::vector<block> &input, std::vector<block> &input_r, Socket &chl){


    PRNG prng(sysRandomSeed());
    u32 recv_input_size;
    coproto::sync_wait(chl.recv(recv_input_size));

    u32 input_size = input.size();
    coproto::sync_wait(chl.send(input_size));

    //okvs, receive from sender
    volePSI::Baxos mPaxos1;
    mPaxos1.init(recv_input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvsSize1 = mPaxos1.size();
    std::vector<block> okvs1(okvsSize1);
    coproto::sync_wait(chl.recv(okvs1));

    // get vole : a + b  = c * d
    block mD = prng.get();
    oc::SilentVoleSender<block,block, oc::CoeffCtxGF128> mVoleSender;
    mVoleSender.mMalType = SilentSecType::SemiHonest;
    mVoleSender.configure(okvsSize1, SilentBaseType::Base);
    AlignedUnVector<block> mB(okvsSize1);
    coproto::sync_wait(mVoleSender.silentSend(mD, mB, prng, chl));


    std::vector<block> diffC(okvsSize1);
    coproto::sync_wait(chl.recv(diffC));


    //compute key
    std::vector<block> oprfKey(okvsSize1);
    for (u32 i = 0; i < okvsSize1; ++i)
    {
        oprfKey[i] = mB[i] ^ mD.gf128Mul(diffC[i]);
    }

    std::vector<block> oprf_output(input_size);
    mPaxos1.decode<block>(input, oprf_output, oprfKey, 1);

    //diffR = oprf_output ^ input_r
    std::vector<block> diffR(input_size);
    for (u32 i = 0; i < input_size; ++i)
    {
        diffR[i] = oprf_output[i] ^ input_r[i];
    }

    //okvs encode(oprf_output, diffR)
    volePSI::Baxos mPaxos2;
    mPaxos2.init(input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvsSize2 = mPaxos2.size();
    std::vector<block> okvs2(okvsSize2);
    mPaxos2.solve<block>(oprf_output, diffR, okvs2, nullptr, 1);

    coproto::sync_wait(chl.send(okvs2));

}

//Send as oprf receiver
//oprf + okvs = opprf
void opprfRecv(std::vector<block> &input, Socket &chl, std::vector<block> &output){

    

    PRNG prng(sysRandomSeed());
    //phase1 oprf : oprf = vole + okvs
    u32 input_size = input.size();
    coproto::sync_wait(chl.send(input_size));

    u32 recv_input_size;
    coproto::sync_wait(chl.recv(recv_input_size));

    //okvs
    volePSI::Baxos mPaxos1;
    mPaxos1.init(input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvsSize1 = mPaxos1.size();
    std::vector<block> okvs1(okvsSize1);
    std::vector<block> values1(input_size);
    mPaxos1.solve<block>(input, values1, okvs1, nullptr, 1);
    coproto::sync_wait(chl.send(okvs1));
    
    // get mA mC of vole: a+b = c*d
    oc::SilentVoleReceiver<block, block, oc::CoeffCtxGF128> mVoleRecver;
    mVoleRecver.mMalType = SilentSecType::SemiHonest;
    mVoleRecver.configure(okvsSize1, SilentBaseType::Base);
    AlignedUnVector<block> mA(okvsSize1);
    AlignedUnVector<block> mC(okvsSize1);
    coproto::sync_wait(mVoleRecver.silentReceive(mC, mA, prng, chl));

    std::vector<block> diffC(okvsSize1);
    for (u32 i = 0; i < okvsSize1; ++i)
    {
        diffC[i] = mC[i] ^ okvs1[i];
    }
    coproto::sync_wait(chl.send(diffC));

    std::vector<block> oprf_output(input_size);
    mPaxos1.decode<block>(input, oprf_output, mA, 1);

    //phase2 okvs
 
    //okvs encode(oprf_output, diffR)
    volePSI::Baxos mPaxos2;
    mPaxos2.init(recv_input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvsSize2 = mPaxos2.size();
    std::vector<block> okvs2(okvsSize2);
    coproto::sync_wait(chl.recv(okvs2));

    std::vector<block> diffR(input_size);
    mPaxos2.decode<block>(oprf_output, diffR, okvs2, 1);
    
    output.resize(input_size);
    for (u32 i = 0; i < input_size; ++i)
    {
        output[i] = oprf_output[i] ^ diffR[i];
    }
}

