#include "peqt/peqt.h"


using namespace volePSI;
using namespace osuCrypto;
namespace cp = coproto;

void runPeqtSender(u64 numPEQTs, Socket &sock, std::vector<block>& sender_inputs)
{

    PRNG prng(sysRandomSeed());
    RsOprfSender sender;

    auto send_task = sender.send(numPEQTs, prng, sock);

    cp::sync_wait(send_task);

    std::vector<block> F_sk_x(numPEQTs);
    if (!sender_inputs.empty()) {
        sender.eval(sender_inputs, F_sk_x);
    }
    cp::sync_wait(sock.send(F_sk_x));
}


void runPeqtReceiver(u64 numPEQTs, Socket &sock, std::vector<block> &receiver_inputs, BitVector &receiver_outputs)
{

    if (receiver_inputs.size() != numPEQTs)
        throw std::runtime_error("Input size does not match numOPRFs");

    PRNG prng(sysRandomSeed());
    RsOprfReceiver recver;

    std::vector<block> F_sk_y(numPEQTs);
    auto recv_task = recver.receive(receiver_inputs, F_sk_y, prng, sock);

    cp::sync_wait(recv_task);

    std::vector<block> F_sk_x(numPEQTs);
    cp::sync_wait(sock.recv(F_sk_x));

    receiver_outputs.resize(numPEQTs);
    for (u64 i = 0; i < numPEQTs; i++)
    {
        if (F_sk_x[i] == F_sk_y[i])
        {
            receiver_outputs[i] = 1;
        }else{
            receiver_outputs[i] = 0;
        }
        
    }
}