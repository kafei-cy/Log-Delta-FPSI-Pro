#include "soprf/sOPRF.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

#include <coproto/Socket/AsioSocket.h>
#include <cryptoTools/Common/CLP.h>
#include <cryptoTools/Crypto/PRNG.h>
#include <secure-join/Prf/AltModPrf.h>

namespace {

struct BenchResult {
    double seconds = 0;
    oc::u64 party0Bytes = 0;
    oc::u64 party1Bytes = 0;
};

BenchResult run_once(std::vector<oc::block> &x, oc::u64 numThreads, bool useOle, bool checkCorrectness)
{
    const oc::u64 n = x.size();
    auto sockets = coproto::AsioSocket::makePair();

    sOPRFSender sender(n, numThreads, useOle, &sockets[0]);
    sOPRFReceiver receiver(n, numThreads, useOle, &sockets[1]);

    sender.setup();
    receiver.setup();

    std::vector<oc::block> y0(n);
    std::vector<oc::block> y1(n);

    std::exception_ptr senderError;
    std::exception_ptr receiverError;

    auto begin = std::chrono::steady_clock::now();
    std::thread senderThread([&] {
        try {
            sender.OPRF(y0);
        } catch (...) {
            senderError = std::current_exception();
        }
    });
    std::thread receiverThread([&] {
        try {
            receiver.OPRF(x, y1);
        } catch (...) {
            receiverError = std::current_exception();
        }
    });

    senderThread.join();
    receiverThread.join();
    auto end = std::chrono::steady_clock::now();

    try {
        if (senderError) {
            std::rethrow_exception(senderError);
        }
        if (receiverError) {
            std::rethrow_exception(receiverError);
        }
    } catch (const std::exception &e) {
        throw std::runtime_error(std::string("sOPRF runtime error: ") + e.what());
    } catch (...) {
        throw std::runtime_error("sOPRF runtime error: unknown exception");
    }

    if (checkCorrectness) {
        auto expectedInput = x;
        std::vector<oc::block> expected(n);
        secJoin::AltModPrf prf(sender.getKey());
        prf.eval(expectedInput, expected);

        for (oc::u64 i = 0; i < n; ++i) {
            const auto actual = y0[i] ^ y1[i];
            if (actual != expected[i]) {
                std::cerr << "actual:   " << actual << std::endl;
                std::cerr << "expected: " << expected[i] << std::endl;
                throw std::runtime_error("sOPRF mismatch at index " + std::to_string(i));
            }
        }
    }

    BenchResult result;
    result.seconds = std::chrono::duration<double>(end - begin).count();
    result.party0Bytes = sockets[0].bytesSent() + sockets[0].bytesReceived();
    result.party1Bytes = sockets[1].bytesSent() + sockets[1].bytesReceived();

    coproto::sync_wait(sockets[0].flush());
    coproto::sync_wait(sockets[1].flush());
    coproto::sync_wait(sockets[0].close());
    coproto::sync_wait(sockets[1].close());

    return result;
}

} // namespace

int main(int argc, char **argv)
{
    oc::CLP cmd;
    cmd.parse(argc, argv);

    const oc::u64 nn = cmd.getOr("nn", 10);
    const oc::u64 n = cmd.getOr("n", 1ull << nn);
    const oc::u64 numThreads = cmd.getOr("nt", 1);
    const oc::u64 reps = cmd.getOr("reps", 3);
    const oc::u64 warmup = cmd.getOr("warmup", 0);
    const bool useOle = cmd.isSet("ole");

    oc::PRNG prng(oc::block(0x66a1ef62af936471, 0xb59c989fb33424d3));
    std::vector<oc::block> x(n);
    prng.get(x.data(), x.size());

    try {
        for (oc::u64 i = 0; i < warmup; ++i) {
            run_once(x, numThreads, useOle, true);
        }

        double totalSeconds = 0;
        long double totalParty0Bytes = 0;
        long double totalParty1Bytes = 0;

        for (oc::u64 i = 0; i < reps; ++i) {
            auto result = run_once(x, numThreads, useOle, true);
            totalSeconds += result.seconds;
            totalParty0Bytes += result.party0Bytes;
            totalParty1Bytes += result.party1Bytes;
        }

        const double avgSeconds = totalSeconds / static_cast<double>(reps);
        const long double avgParty0Bytes = totalParty0Bytes / static_cast<long double>(reps);
        const long double avgParty1Bytes = totalParty1Bytes / static_cast<long double>(reps);
        const long double avgChannelBytes = (avgParty0Bytes + avgParty1Bytes) / 2.0L;

        std::cout << "[SUCCESS] sOPRF benchmark passed." << std::endl;
        std::cout << "mode=" << (useOle ? "OLE" : "F4-OT")
                  << ", n=" << n
                  << ", reps=" << reps
                  << ", warmup=" << warmup
                  << ", threads=" << std::max<oc::u64>(1, numThreads) << std::endl;
        std::cout << std::fixed << std::setprecision(6);
        std::cout << "avg_total_time_ms=" << avgSeconds * 1000.0 << std::endl;
        std::cout << std::setprecision(3);
        std::cout << "avg_time_ns_per_op=" << avgSeconds * 1e9 / static_cast<double>(n) << std::endl;
        std::cout << "avg_channel_bytes=" << static_cast<double>(avgChannelBytes) << std::endl;
        std::cout << "avg_channel_bytes_per_op=" << static_cast<double>(avgChannelBytes / n) << std::endl;
        std::cout << "avg_party0_bytes=" << static_cast<double>(avgParty0Bytes) << std::endl;
        std::cout << "avg_party1_bytes=" << static_cast<double>(avgParty1Bytes) << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "[FAILURE] " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
