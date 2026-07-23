#include "apart/l_p_protocol_one.h"
#include "apart/l_p_protocol_profile.h"
#include "apart/l_p_protocol_two.h"
#include "apart/l_p_protocol_three.h"
#include "opprf/opprf.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <coproto/Socket/AsioSocket.h>
#include <cryptoTools/Common/CLP.h>
#include <cryptoTools/Crypto/PRNG.h>

namespace {

const block kCommonSeed = block(0x66a1ef62af936471, 0xb59c989fb33424d3);
const block kSenderSeed = block(0x13579bdf2468ace0, 0x1020304050607080);
const block kReceiverSeed = block(0xfedcba9876543210, 0x8877665544332211);
const block kAbortBlock = block(23456789, 12345678);

using ProtocolFn = void (*)(u32,
                            u32,
                            u32,
                            u32,
                            u32,
                            u32,
                            std::vector<u64> &,
                            Socket &,
                            std::vector<u64> &);
using SoprfProtocolFn = void (*)(u32,
                                 u32,
                                 u32,
                                 u32,
                                 u32,
                                 u32,
                                 std::vector<u64> &,
                                 Socket &,
                                 std::vector<u64> &,
                                 soprf_runtime::Stats *);

struct ProtocolCase {
    u32 id;
    const char *name;
    ProtocolFn fn = nullptr;
    SoprfProtocolFn soprfFn = nullptr;
};

struct RunResult {
    double milliseconds = 0;
    double rawMilliseconds = 0;
    double measuredSoprfMilliseconds = 0;
    double theorySoprfMilliseconds = 0;
    double megabytes = 0;
    double rawMegabytes = 0;
    double measuredSoprfMegabytes = 0;
    double theorySoprfMegabytes = 0;
    u64 soprfSlots = 0;
    u64 matches = 0;
};

enum class InputMode {
    Exact,
    Fuzzy,
    Boundary,
    Mixed,
};

struct PreparedInput {
    std::vector<u64> senderInput;
    std::vector<u64> receiverInput;
    std::vector<u64> expectedOutputValues;
};

void throwIfThreadFailed(const std::string &name, const std::exception_ptr &error)
{
    if (!error) {
        return;
    }

    try {
        std::rethrow_exception(error);
    } catch (const std::exception &e) {
        throw std::runtime_error(name + " failed: " + e.what());
    } catch (...) {
        throw std::runtime_error(name + " failed with unknown exception");
    }
}

InputMode parseInputMode(const std::string &mode)
{
    if (mode == "exact") {
        return InputMode::Exact;
    }
    if (mode == "fuzzy") {
        return InputMode::Fuzzy;
    }
    if (mode == "boundary") {
        return InputMode::Boundary;
    }
    if (mode == "mixed") {
        return InputMode::Mixed;
    }
    throw std::runtime_error("unknown -input mode: " + mode);
}

const char *inputModeName(InputMode mode)
{
    switch (mode) {
    case InputMode::Exact:
        return "exact";
    case InputMode::Fuzzy:
        return "fuzzy";
    case InputMode::Boundary:
        return "boundary";
    case InputMode::Mixed:
        return "mixed";
    }
    return "unknown";
}

std::vector<u64> makePartyInput(u64 numElements, u32 dimension, const std::vector<u64> &intersection, block seed)
{
    std::vector<u64> input(numElements * dimension);
    PRNG prng(seed);
    prng.get<u64>(input.data(), input.size());

    if (!intersection.empty()) {
        std::memcpy(input.data(), intersection.data(), intersection.size() * sizeof(u64));
    }

    return input;
}

PreparedInput makeExactInput(u32 numElements, u32 interSize, u32 dimension)
{
    PRNG commonPrng(kCommonSeed);
    std::vector<u64> intersection(static_cast<u64>(interSize) * dimension);
    commonPrng.get<u64>(intersection.data(), intersection.size());

    PreparedInput prepared;
    prepared.senderInput = makePartyInput(numElements, dimension, intersection, kSenderSeed);
    prepared.receiverInput = makePartyInput(numElements, dimension, intersection, kReceiverSeed);
    prepared.expectedOutputValues.reserve(interSize);
    for (u32 i = 0; i < interSize; ++i) {
        prepared.expectedOutputValues.push_back(prepared.senderInput[static_cast<u64>(i) * dimension]);
    }
    return prepared;
}

void fillPoint(std::vector<u64> &input, u64 item, u32 dimension, u64 base, u64 spacing)
{
    for (u32 k = 0; k < dimension; ++k) {
        input[item * dimension + k] = base + static_cast<u64>(k) * (spacing / 8 + 1);
    }
}

void copySenderPoint(std::vector<u64> &receiverInput,
                     const std::vector<u64> &senderInput,
                     u64 item,
                     u32 dimension)
{
    for (u32 k = 0; k < dimension; ++k) {
        receiverInput[item * dimension + k] = senderInput[item * dimension + k];
    }
}

void makeLpNearSender(std::vector<u64> &receiverInput,
                      const std::vector<u64> &senderInput,
                      u64 item,
                      u32 dimension,
                      u32 delta,
                      u64 offset)
{
    copySenderPoint(receiverInput, senderInput, item, dimension);
    if (delta != 0 && dimension != 0) {
        receiverInput[item * dimension] = senderInput[item * dimension] + offset;
    }
}

PreparedInput makeStructuredInput(u32 numElements, u32 interSize, u32 dimension, u32 delta, InputMode mode)
{
    const u64 spacing = static_cast<u64>(delta) * 16 + 8192;
    const u64 senderBase = (1ULL << 32) + spacing * 32;
    const u64 receiverBase = senderBase + spacing * (static_cast<u64>(numElements) + 1024);

    PreparedInput prepared;
    prepared.senderInput.resize(static_cast<u64>(numElements) * dimension);
    prepared.receiverInput.resize(static_cast<u64>(numElements) * dimension);
    prepared.expectedOutputValues.reserve(interSize);

    for (u32 i = 0; i < numElements; ++i) {
        fillPoint(prepared.senderInput, i, dimension, senderBase + static_cast<u64>(i) * spacing, spacing);
        fillPoint(prepared.receiverInput, i, dimension, receiverBase + static_cast<u64>(i) * spacing, spacing);
    }

    for (u32 i = 0; i < interSize; ++i) {
        if (mode == InputMode::Fuzzy) {
            const u64 offset = delta == 0 ? 0 : 1 + (i % delta);
            makeLpNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, delta, offset);
        } else if (mode == InputMode::Boundary) {
            makeLpNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, delta, delta);
        } else {
            if (i % 3 == 0) {
                copySenderPoint(prepared.receiverInput, prepared.senderInput, i, dimension);
            } else if (i % 3 == 1) {
                const u64 offset = delta == 0 ? 0 : 1 + (i % delta);
                makeLpNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, delta, offset);
            } else {
                makeLpNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, delta, delta);
            }
        }
        prepared.expectedOutputValues.push_back(prepared.senderInput[static_cast<u64>(i) * dimension]);
    }

    const u32 falseStart = interSize;
    const u32 falseCount = std::min<u32>(interSize, numElements > falseStart ? numElements - falseStart : 0);
    for (u32 i = 0; i < falseCount; ++i) {
        const u32 item = falseStart + i;
        copySenderPoint(prepared.receiverInput, prepared.senderInput, item, dimension);
        if (dimension != 0) {
            prepared.receiverInput[static_cast<u64>(item) * dimension] =
                prepared.senderInput[static_cast<u64>(item) * dimension] + static_cast<u64>(delta) + 1;
        }
    }

    return prepared;
}

PreparedInput makePreparedInput(u32 numElements, u32 interSize, u32 dimension, u32 delta, InputMode mode)
{
    if (mode == InputMode::Exact) {
        return makeExactInput(numElements, interSize, dimension);
    }
    return makeStructuredInput(numElements, interSize, dimension, delta, mode);
}

std::vector<u64> nonAbortOutputValues(const std::vector<u64> &output)
{
    std::vector<u64> values;
    for (u64 value : output) {
        if (value != kAbortBlock.mData[0]) {
            values.push_back(value);
        }
    }
    return values;
}

RunResult runOnce(const ProtocolCase &protocol,
                  u32 numElements,
                  u32 interSize,
                  u32 dimension,
                  u32 delta,
                  u32 pNorm,
                  InputMode inputMode,
                  bool checkCorrectness)
{
    PreparedInput prepared = makePreparedInput(numElements, interSize, dimension, delta, inputMode);
    auto sockets = coproto::AsioSocket::makePair();

    std::vector<u64> senderOutput;
    std::vector<u64> receiverOutput;
    soprf_runtime::Stats senderSoprfStats;
    soprf_runtime::Stats receiverSoprfStats;
    std::exception_ptr senderError;
    std::exception_ptr receiverError;

    const auto begin = std::chrono::steady_clock::now();
    std::thread senderThread([&] {
        try {
            if (protocol.soprfFn) {
                protocol.soprfFn(0, numElements, numElements, dimension, delta, pNorm, prepared.senderInput, sockets[0], senderOutput, &senderSoprfStats);
            } else {
                protocol.fn(0, numElements, numElements, dimension, delta, pNorm, prepared.senderInput, sockets[0], senderOutput);
            }
        } catch (...) {
            senderError = std::current_exception();
        }
    });

    std::thread receiverThread([&] {
        try {
            if (protocol.soprfFn) {
                protocol.soprfFn(1, numElements, numElements, dimension, delta, pNorm, prepared.receiverInput, sockets[1], receiverOutput, &receiverSoprfStats);
            } else {
                protocol.fn(1, numElements, numElements, dimension, delta, pNorm, prepared.receiverInput, sockets[1], receiverOutput);
            }
        } catch (...) {
            receiverError = std::current_exception();
        }
    });

    senderThread.join();
    receiverThread.join();
    const auto end = std::chrono::steady_clock::now();

    throwIfThreadFailed("sender", senderError);
    throwIfThreadFailed("receiver", receiverError);

    coproto::sync_wait(sockets[0].flush());
    coproto::sync_wait(sockets[1].flush());

    RunResult result;
    result.rawMilliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
    const auto party0Bytes = sockets[0].bytesSent() + sockets[0].bytesReceived();
    const auto party1Bytes = sockets[1].bytesSent() + sockets[1].bytesReceived();
    result.rawMegabytes = ((party0Bytes + party1Bytes) / 2.0) / 1024.0 / 1024.0;
    result.milliseconds = result.rawMilliseconds;
    result.megabytes = result.rawMegabytes;

    if (protocol.soprfFn) {
        const double measuredSoprfMs = std::max(senderSoprfStats.elapsedMs(), receiverSoprfStats.elapsedMs());
        const double measuredSoprfMb = ((senderSoprfStats.bytes() + receiverSoprfStats.bytes()) / 2.0) / 1024.0 / 1024.0;
        const u64 totalOps = std::max(senderSoprfStats.slots, receiverSoprfStats.slots);
        const double theorySoprfMs = static_cast<double>(totalOps) * 7.1 / 1000.0;
        const double theorySoprfMb = (static_cast<double>(totalOps) * 1174.0 / 8.0) / 1024.0 / 1024.0;

        result.soprfSlots = totalOps;
        result.measuredSoprfMilliseconds = measuredSoprfMs;
        result.measuredSoprfMegabytes = measuredSoprfMb;
        result.theorySoprfMilliseconds = theorySoprfMs;
        result.theorySoprfMegabytes = theorySoprfMb;
        result.milliseconds = std::max(0.0, result.rawMilliseconds - measuredSoprfMs) + theorySoprfMs;
        result.megabytes = std::max(0.0, result.rawMegabytes - measuredSoprfMb) + theorySoprfMb;
    }

    std::vector<u64> observedValues = nonAbortOutputValues(receiverOutput);
    result.matches = observedValues.size();

    coproto::sync_wait(sockets[0].close());
    coproto::sync_wait(sockets[1].close());

    if (checkCorrectness) {
        std::vector<u64> expectedValues = prepared.expectedOutputValues;
        std::sort(expectedValues.begin(), expectedValues.end());
        std::sort(observedValues.begin(), observedValues.end());
        if (observedValues != expectedValues) {
            throw std::runtime_error(std::string(protocol.name) + " mismatch in " +
                                     inputModeName(inputMode) + " mode: expected " +
                                     std::to_string(expectedValues.size()) + " matches, got " +
                                     std::to_string(observedValues.size()));
        }
    }

    return result;
}

RunResult runOnceNetwork(const ProtocolCase &protocol,
                         u32 role,
                         u32 numElements,
                         u32 interSize,
                         u32 dimension,
                         u32 delta,
                         u32 pNorm,
                         InputMode inputMode,
                         bool checkCorrectness)
{
    PreparedInput prepared = makePreparedInput(numElements, interSize, dimension, delta, inputMode);
    Socket chl = coproto::asioConnect("localhost:" + std::to_string(PORT + 402), role);

    std::vector<u64> output;
    soprf_runtime::Stats soprfStats;
    std::vector<u64> &partyInput = role == 0 ? prepared.senderInput : prepared.receiverInput;

    const auto begin = std::chrono::steady_clock::now();
    if (protocol.soprfFn) {
        protocol.soprfFn(role, numElements, numElements, dimension, delta, pNorm, partyInput, chl, output, &soprfStats);
    } else {
        protocol.fn(role, numElements, numElements, dimension, delta, pNorm, partyInput, chl, output);
    }
    const auto end = std::chrono::steady_clock::now();
    coproto::sync_wait(chl.flush());

    double rawMilliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
    double rawMegabytes = (chl.bytesSent() + chl.bytesReceived()) / 1024.0 / 1024.0;
    double measuredSoprfMs = protocol.soprfFn ? soprfStats.elapsedMs() : 0.0;
    double measuredSoprfMb = protocol.soprfFn ? soprfStats.bytes() / 1024.0 / 1024.0 : 0.0;
    u64 totalOps = protocol.soprfFn ? soprfStats.slots : 0;

    if (role == 0) {
        coproto::sync_wait(chl.send(rawMilliseconds));
        coproto::sync_wait(chl.send(rawMegabytes));
        coproto::sync_wait(chl.send(measuredSoprfMs));
        coproto::sync_wait(chl.send(measuredSoprfMb));
        coproto::sync_wait(chl.send(totalOps));
        coproto::sync_wait(chl.flush());
    } else {
        double peerRawMilliseconds = 0;
        double peerRawMegabytes = 0;
        double peerMeasuredSoprfMs = 0;
        double peerMeasuredSoprfMb = 0;
        u64 peerTotalOps = 0;
        coproto::sync_wait(chl.recv(peerRawMilliseconds));
        coproto::sync_wait(chl.recv(peerRawMegabytes));
        coproto::sync_wait(chl.recv(peerMeasuredSoprfMs));
        coproto::sync_wait(chl.recv(peerMeasuredSoprfMb));
        coproto::sync_wait(chl.recv(peerTotalOps));

        rawMilliseconds = std::max(rawMilliseconds, peerRawMilliseconds);
        rawMegabytes = (rawMegabytes + peerRawMegabytes) / 2.0;
        measuredSoprfMs = std::max(measuredSoprfMs, peerMeasuredSoprfMs);
        measuredSoprfMb = (measuredSoprfMb + peerMeasuredSoprfMb) / 2.0;
        totalOps = std::max(totalOps, peerTotalOps);
    }

    RunResult result;
    result.rawMilliseconds = rawMilliseconds;
    result.rawMegabytes = rawMegabytes;
    result.milliseconds = result.rawMilliseconds;
    result.megabytes = result.rawMegabytes;

    if (protocol.soprfFn) {
        const double theorySoprfMs = static_cast<double>(totalOps) * 7.1 / 1000.0;
        const double theorySoprfMb = (static_cast<double>(totalOps) * 1174.0 / 8.0) / 1024.0 / 1024.0;

        result.soprfSlots = totalOps;
        result.measuredSoprfMilliseconds = measuredSoprfMs;
        result.measuredSoprfMegabytes = measuredSoprfMb;
        result.theorySoprfMilliseconds = theorySoprfMs;
        result.theorySoprfMegabytes = theorySoprfMb;
        result.milliseconds = std::max(0.0, result.rawMilliseconds - measuredSoprfMs) + theorySoprfMs;
        result.megabytes = std::max(0.0, result.rawMegabytes - measuredSoprfMb) + theorySoprfMb;
    }

    std::vector<u64> observedValues = nonAbortOutputValues(output);
    result.matches = observedValues.size();

    coproto::sync_wait(chl.close());

    if (checkCorrectness && role == 1) {
        std::vector<u64> expectedValues = prepared.expectedOutputValues;
        std::sort(expectedValues.begin(), expectedValues.end());
        std::sort(observedValues.begin(), observedValues.end());
        if (observedValues != expectedValues) {
            throw std::runtime_error(std::string(protocol.name) + " mismatch in " +
                                     inputModeName(inputMode) + " mode: expected " +
                                     std::to_string(expectedValues.size()) + " matches, got " +
                                     std::to_string(observedValues.size()));
        }
    }

    return result;
}

const std::vector<ProtocolCase> &protocolCases()
{
    static const std::vector<ProtocolCase> cases = {
        {1, "lp_apart_opprf_ecips_ssifmat_ps", L_P_FPSI_one, nullptr},
        {2, "lp_apart_opprf_ecips_ps_ifmat", L_P_FPSI_two, nullptr},
        {3, "lp_apart_soprf_ecips", nullptr, L_P_FPSI_three},
    };
    return cases;
}

} // namespace

int main(int argc, char **argv)
{
    oc::CLP cmd;
    cmd.parse(argc, argv);

    const u32 mm = cmd.getOr("mm", 12);
    const u32 numElements = cmd.getOr("m", 1ull << mm);
    const u32 interSize = cmd.getOr("s", 32);
    const u32 dimension = cmd.getOr("d", 2);
    const u32 delta = cmd.getOr("delta", 256);
    const u32 pNorm = cmd.getOr("p", 2);
    const u32 selectedProtocol = cmd.getOr("proto", 0);
    const u32 reps = std::max<u32>(1, cmd.getOr("reps", 1));
    const u32 warmup = cmd.getOr("warmup", 0);
    const InputMode inputMode = parseInputMode(cmd.getOr("input", std::string("exact")));
    const bool noCheck = cmd.isSet("nc");
    const bool makePairMode = cmd.isSet("makePair");
    const bool hasRole = cmd.isSet("r");
    const u32 role = cmd.getOr("r", 0);
    log_delta::opprf::setBackend(log_delta::opprf::Backend::Custom);

    if (interSize > numElements) {
        std::cerr << "Invalid parameters: -s must be <= set size." << std::endl;
        return 1;
    }
    if (pNorm == 0) {
        std::cerr << "Invalid parameters: -p must be >= 1." << std::endl;
        return 1;
    }
    if (makePairMode && hasRole) {
        std::cerr << "Invalid mode: -makePair cannot be combined with -r." << std::endl;
        return 1;
    }
    if (!makePairMode && !hasRole) {
        std::cerr << "Two-process mode is the default. Specify -r 0 or -r 1, or use -makePair explicitly." << std::endl;
        return 1;
    }
    if (!makePairMode && role > 1) {
        std::cerr << "Invalid parameters: -r must be 0 or 1." << std::endl;
        return 1;
    }
    if (!makePairMode && selectedProtocol == 0) {
        std::cerr << "Two-process mode requires a single -proto value: 1/2/3." << std::endl;
        return 1;
    }

    std::cout << "apart L_p protocols" << std::endl;
    std::cout << "m=" << numElements
              << ", s=" << interSize
              << ", d=" << dimension
              << ", delta=" << delta
              << ", p=" << pNorm
              << ", input=" << inputModeName(inputMode)
              << ", mode=" << (makePairMode ? "makePair" : "two-process")
              << (makePairMode ? "" : ", role=")
              << (makePairMode ? "" : std::to_string(role))
              << ", reps=" << reps
              << ", warmup=" << warmup << std::endl;

    bool ranAny = false;
    for (const auto &protocol : protocolCases()) {
        if (selectedProtocol != 0 && selectedProtocol != protocol.id) {
            continue;
        }

        ranAny = true;
        if (makePairMode) {
            for (u32 i = 0; i < warmup; ++i) {
                runOnce(protocol, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
            }

            double totalMs = 0;
            double totalMb = 0;
            u64 lastMatches = 0;
            for (u32 i = 0; i < reps; ++i) {
                RunResult result = runOnce(protocol, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
                totalMs += result.milliseconds;
                totalMb += result.megabytes;
                lastMatches = result.matches;
            }

            std::cout << std::fixed << std::setprecision(3)
                      << protocol.name
                      << " time_ms=" << (totalMs / reps)
                      << " comm_MB=" << (totalMb / reps)
                      << " matches=" << lastMatches;

            if (!noCheck) {
                std::cout << " [SUCCESS]";
            }
            std::cout << std::endl;
            continue;
        }

        for (u32 i = 0; i < warmup; ++i) {
            runOnceNetwork(protocol, role, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
        }

        double totalMs = 0;
        double totalMb = 0;
        u64 lastMatches = 0;
        for (u32 i = 0; i < reps; ++i) {
            RunResult result = runOnceNetwork(protocol, role, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
            totalMs += result.milliseconds;
            totalMb += result.megabytes;
            lastMatches = result.matches;
        }

        if (role == 1) {
            std::cout << std::fixed << std::setprecision(3)
                      << protocol.name
                      << " time_ms=" << (totalMs / reps)
                      << " comm_MB=" << (totalMb / reps)
                      << " matches=" << lastMatches;

            if (!noCheck) {
                std::cout << " [SUCCESS]";
            }
            std::cout << std::endl;
        }
    }

    if (!ranAny) {
        std::cerr << "Unknown -proto value. Use 0 for all in -makePair mode, or 1/2/3." << std::endl;
        return 1;
    }

    return 0;
}
