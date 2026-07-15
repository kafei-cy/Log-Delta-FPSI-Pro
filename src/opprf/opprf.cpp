#include "apart/l_infty_protocol_profile.h"
#include "opprf/opprf.h"

#include <volePSI/RsOpprf.h>

#include <cstdlib>
#include <iostream>

using namespace osuCrypto;
namespace cp = coproto;
namespace li_profile = log_delta::apart_l_infty::profile;

namespace {

bool opprfSizeDebug()
{
    const char *value = std::getenv("LOG_DELTA_OPPRF_SIZE_DEBUG");
    return value != nullptr && value[0] != '\0' && value[0] != '0';
}

}

void opprfSend(std::vector<block> &input, std::vector<block> &input_r, Socket &chl)
{
    li_profile::PhaseTrace trace("opprfSend_rsopprf", 1);

    u64 recv_input_size = 0;
    coproto::sync_wait(chl.recv(recv_input_size));

    const u64 input_size = input.size();
    coproto::sync_wait(chl.send(input_size));
    if (opprfSizeDebug()) {
        std::cerr << "[opprfSend] receiver_query_size=" << recv_input_size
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

void opprfRecv(std::vector<block> &input, Socket &chl, std::vector<block> &output)
{
    li_profile::PhaseTrace trace("opprfRecv_rsopprf", 0);

    const u64 input_size = input.size();
    coproto::sync_wait(chl.send(input_size));

    u64 sender_input_size = 0;
    coproto::sync_wait(chl.recv(sender_input_size));
    if (opprfSizeDebug()) {
        std::cerr << "[opprfRecv] receiver_query_size=" << input_size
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
