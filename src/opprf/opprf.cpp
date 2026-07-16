#include "apart/l_infty_protocol_profile.h"
#include "opprf/opprf.h"

#include <volePSI/RsOpprf.h>

#include <atomic>
#include <cstdlib>
#include <iostream>

using namespace osuCrypto;
namespace cp = coproto;
namespace li_profile = log_delta::apart_l_infty::profile;

namespace {

std::atomic<int> g_backend(static_cast<int>(log_delta::opprf::Backend::RsOpprf));

bool opprfSizeDebug()
{
    const char *value = std::getenv("LOG_DELTA_OPPRF_SIZE_DEBUG");
    return value != nullptr && value[0] != '\0' && value[0] != '0';
}

void customOpprfSend(std::vector<block> &input, std::vector<block> &input_r, Socket &chl)
{
    li_profile::PhaseTrace trace("opprfSend_custom", 1);

    PRNG prng(sysRandomSeed());
    u32 recv_input_size = 0;
    coproto::sync_wait(chl.recv(recv_input_size));

    const u32 input_size = static_cast<u32>(input.size());
    coproto::sync_wait(chl.send(input_size));
    if (opprfSizeDebug()) {
        std::cerr << "[customOpprfSend] receiver_query_size=" << recv_input_size
                  << " sender_programmed_size=" << input_size << std::endl;
    }
    trace.mark("size_exchange");

    volePSI::Baxos mPaxos1;
    mPaxos1.init(recv_input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0, 0));
    const u32 okvsSize1 = mPaxos1.size();
    std::vector<block> okvs1(okvsSize1);
    coproto::sync_wait(chl.recv(okvs1));
    trace.mark("okvs_recv");

    block mD = prng.get();
    oc::SilentVoleSender<block, block, oc::CoeffCtxGF128> mVoleSender;
    mVoleSender.mMalType = SilentSecType::SemiHonest;
    mVoleSender.configure(okvsSize1, SilentBaseType::Base);
    AlignedUnVector<block> mB(okvsSize1);
    coproto::sync_wait(mVoleSender.silentSend(mD, mB, prng, chl));
    trace.mark("silent_vole_send");

    std::vector<block> diffC(okvsSize1);
    coproto::sync_wait(chl.recv(diffC));
    trace.mark("diffc_recv");

    std::vector<block> oprfKey(okvsSize1);
    for (u32 i = 0; i < okvsSize1; ++i) {
        oprfKey[i] = mB[i] ^ mD.gf128Mul(diffC[i]);
    }

    std::vector<block> oprf_output(input_size);
    mPaxos1.decode<block>(input, oprf_output, oprfKey, 1);
    trace.mark("oprf_decode");

    std::vector<block> diffR(input_size);
    for (u32 i = 0; i < input_size; ++i) {
        diffR[i] = oprf_output[i] ^ input_r[i];
    }

    volePSI::Baxos mPaxos2;
    mPaxos2.init(input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0, 0));
    const u32 okvsSize2 = mPaxos2.size();
    std::vector<block> okvs2(okvsSize2);
    mPaxos2.solve<block>(oprf_output, diffR, okvs2, nullptr, 1);
    trace.mark("response_okvs_solve");

    coproto::sync_wait(chl.send(okvs2));
    trace.mark("response_okvs_send");
    trace.print();
}

void customOpprfRecv(std::vector<block> &input, Socket &chl, std::vector<block> &output)
{
    li_profile::PhaseTrace trace("opprfRecv_custom", 0);

    PRNG prng(sysRandomSeed());
    const u32 input_size = static_cast<u32>(input.size());
    coproto::sync_wait(chl.send(input_size));

    u32 recv_input_size = 0;
    coproto::sync_wait(chl.recv(recv_input_size));
    if (opprfSizeDebug()) {
        std::cerr << "[customOpprfRecv] receiver_query_size=" << input_size
                  << " sender_programmed_size=" << recv_input_size << std::endl;
    }
    trace.mark("size_exchange");

    volePSI::Baxos mPaxos1;
    mPaxos1.init(input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0, 0));
    const u32 okvsSize1 = mPaxos1.size();
    std::vector<block> okvs1(okvsSize1);
    std::vector<block> values1(input_size);
    mPaxos1.solve<block>(input, values1, okvs1, nullptr, 1);
    coproto::sync_wait(chl.send(okvs1));
    trace.mark("okvs_send");

    oc::SilentVoleReceiver<block, block, oc::CoeffCtxGF128> mVoleRecver;
    mVoleRecver.mMalType = SilentSecType::SemiHonest;
    mVoleRecver.configure(okvsSize1, SilentBaseType::Base);
    AlignedUnVector<block> mA(okvsSize1);
    AlignedUnVector<block> mC(okvsSize1);
    coproto::sync_wait(mVoleRecver.silentReceive(mC, mA, prng, chl));
    trace.mark("silent_vole_recv");

    std::vector<block> diffC(okvsSize1);
    for (u32 i = 0; i < okvsSize1; ++i) {
        diffC[i] = mC[i] ^ okvs1[i];
    }
    coproto::sync_wait(chl.send(diffC));
    trace.mark("diffc_send");

    std::vector<block> oprf_output(input_size);
    mPaxos1.decode<block>(input, oprf_output, mA, 1);
    trace.mark("oprf_decode");

    volePSI::Baxos mPaxos2;
    mPaxos2.init(recv_input_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0, 0));
    const u32 okvsSize2 = mPaxos2.size();
    std::vector<block> okvs2(okvsSize2);
    coproto::sync_wait(chl.recv(okvs2));
    trace.mark("response_okvs_recv");

    std::vector<block> diffR(input_size);
    mPaxos2.decode<block>(oprf_output, diffR, okvs2, 1);

    output.resize(input_size);
    for (u32 i = 0; i < input_size; ++i) {
        output[i] = oprf_output[i] ^ diffR[i];
    }
    trace.mark("response_decode");
    trace.print();
}

void rsOpprfSend(std::vector<block> &input, std::vector<block> &input_r, Socket &chl)
{
    li_profile::PhaseTrace trace("opprfSend_rsopprf", 1);

    u64 recv_input_size = 0;
    coproto::sync_wait(chl.recv(recv_input_size));

    const u64 input_size = input.size();
    coproto::sync_wait(chl.send(input_size));
    if (opprfSizeDebug()) {
        std::cerr << "[rsOpprfSend] receiver_query_size=" << recv_input_size
                  << " sender_programmed_size=" << input_size << std::endl;
    }
    trace.mark("size_exchange");

    PRNG prng(sysRandomSeed());
    volePSI::RsOpprfSender sender;
    sender.mOprfSender.mMalicious = false;
    sender.mOprfSender.mVoleSender.mMalType = SilentSecType::SemiHonest;
    coproto::sync_wait(sender.send(recv_input_size, input, input_r, prng, 1, chl));
    trace.mark("rsopprf_send");
    trace.print();
}

void rsOpprfRecv(std::vector<block> &input, Socket &chl, std::vector<block> &output)
{
    li_profile::PhaseTrace trace("opprfRecv_rsopprf", 0);

    const u64 input_size = input.size();
    coproto::sync_wait(chl.send(input_size));

    u64 sender_input_size = 0;
    coproto::sync_wait(chl.recv(sender_input_size));
    if (opprfSizeDebug()) {
        std::cerr << "[rsOpprfRecv] receiver_query_size=" << input_size
                  << " sender_programmed_size=" << sender_input_size << std::endl;
    }
    trace.mark("size_exchange");

    output.resize(input.size());
    PRNG prng(sysRandomSeed());
    volePSI::RsOpprfReceiver receiver;
    receiver.mOprfReceiver.mMalicious = false;
    receiver.mOprfReceiver.mVoleRecver.mMalType = SilentSecType::SemiHonest;
    coproto::sync_wait(receiver.receive(sender_input_size, input, output, prng, 1, chl));
    trace.mark("rsopprf_recv");
    trace.print();
}

} // namespace

namespace log_delta::opprf {

void setBackend(Backend backend)
{
    g_backend.store(static_cast<int>(backend), std::memory_order_relaxed);
}

Backend currentBackend()
{
    return static_cast<Backend>(g_backend.load(std::memory_order_relaxed));
}

} // namespace log_delta::opprf

void opprfSend(std::vector<block> &input, std::vector<block> &input_r, Socket &chl)
{
    if (log_delta::opprf::currentBackend() == log_delta::opprf::Backend::Custom) {
        customOpprfSend(input, input_r, chl);
    } else {
        rsOpprfSend(input, input_r, chl);
    }
}

void opprfRecv(std::vector<block> &input, Socket &chl, std::vector<block> &output)
{
    if (log_delta::opprf::currentBackend() == log_delta::opprf::Backend::Custom) {
        customOpprfRecv(input, chl, output);
    } else {
        rsOpprfRecv(input, chl, output);
    }
}
