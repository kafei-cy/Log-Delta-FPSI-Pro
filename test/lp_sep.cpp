#include "separate/l_p_separate_protocol_one.h"
#include "separate/l_p_separate_protocol_two.h"
#include "separate/l_p_separate_protocol_three.h"
#include "separate/l_p_prefix_mode.h"
#include "common/define.h"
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
namespace sep_lp = log_delta::separate_lp;

const block kCommonSeed = block(0x66a1ef62af936471, 0xb59c989fb33424d3);
const block kSenderSeed = block(0x13579bdf2468ace0, 0x1020304050607080);
const block kReceiverSeed = block(0xfedcba9876543210, 0x8877665544332211);
const block kAbortBlock = block(23456789, 12345678);

using ProtocolFn = void (*)(u32, u32, u32, u32, u32, u32, std::vector<u64> &, Socket &, std::vector<u64> &, u64 &, simulate_soprf::Stats *, simulate_ecss::Stats *);

struct ProtocolCase {
    u32 id;
    const char *name;
    ProtocolFn fn;
    bool extraSoprfSlots = false;
};

struct RunResult {
    double milliseconds = 0;
    double megabytes = 0;
    double rawMilliseconds = 0;
    double rawMegabytes = 0;
    double measuredSoprfMs = 0;
    double measuredSoprfMegabytes = 0;
    double measuredEcssMs = 0;
    double measuredEcssMegabytes = 0;
    double theorySoprfMs = 0;
    double theorySoprfMegabytes = 0;
    double theoryEcssMs = 0;
    double theoryEcssMegabytes = 0;
    u64 dIdgSenderSoprfSlots = 0;
    u64 dIdgTheorySoprfSlots = 0;
    u64 outerSoprfSlots = 0;
    u64 totalTheorySoprfSlots = 0;
    u64 idealEcssOps = 0;
    u64 measuredSoprfSlots = 0;
    u64 measuredEcssOps = 0;
    u64 receiverSoprfSlots = 0;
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
    if (!error) return;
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
    if (mode == "exact") return InputMode::Exact;
    if (mode == "fuzzy") return InputMode::Fuzzy;
    if (mode == "boundary") return InputMode::Boundary;
    if (mode == "mixed") return InputMode::Mixed;
    throw std::runtime_error("unknown -input mode: " + mode);
}

const char *inputModeName(InputMode mode)
{
    switch (mode) {
    case InputMode::Exact: return "exact";
    case InputMode::Fuzzy: return "fuzzy";
    case InputMode::Boundary: return "boundary";
    case InputMode::Mixed: return "mixed";
    }
    return "unknown";
}

DIdgMode parseDIDGMode(const std::string &mode)
{
    if (mode == "legacy") return DIdgMode::Legacy;
    if (mode == "localmap") return DIdgMode::LocalMap;
    throw std::runtime_error("unknown -didg mode: " + mode);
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
    if (mode == InputMode::Exact) return makeExactInput(numElements, interSize, dimension);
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

u32 fullPrefixSize(u32 delta)
{
    return std::floor(std::log2(2 * delta + 1)) + 1;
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
    u64 senderSoprfNum = 0;
    u64 receiverSoprfNum = 0;
    simulate_soprf::Stats senderSoprfStats;
    simulate_soprf::Stats receiverSoprfStats;
    simulate_ecss::Stats senderEcssStats;
    simulate_ecss::Stats receiverEcssStats;
    std::exception_ptr senderError;
    std::exception_ptr receiverError;

    const auto begin = std::chrono::steady_clock::now();
    std::thread senderThread([&] {
        try {
            protocol.fn(0, numElements, numElements, dimension, delta, pNorm, prepared.senderInput, sockets[0], senderOutput, senderSoprfNum, &senderSoprfStats, &senderEcssStats);
        } catch (...) {
            senderError = std::current_exception();
        }
    });

    std::thread receiverThread([&] {
        try {
            protocol.fn(1, numElements, numElements, dimension, delta, pNorm, prepared.receiverInput, sockets[1], receiverOutput, receiverSoprfNum, &receiverSoprfStats, &receiverEcssStats);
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
    const double rawMilliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
    const auto party0Bytes = sockets[0].bytesSent() + sockets[0].bytesReceived();
    const auto party1Bytes = sockets[1].bytesSent() + sockets[1].bytesReceived();
    const double rawMegabytes = ((party0Bytes + party1Bytes) / 2.0) / 1024.0 / 1024.0;

    const u64 measuredEcssOps = std::max(senderEcssStats.ops, receiverEcssStats.ops);
    const bool localMapDIDG = currentDIDGMode() == DIdgMode::LocalMap;
    const bool useSparsePrefix = sep_lp::useSparsePrefix();
    const u32 dIdgPrefixesSize = useSparsePrefix ? prefix_sparse_size(delta) : fullPrefixSize(delta);
    const u32 outerPrefixesSize = sep_lp::coordinatePrefixSize(delta);
    // Only dIDG's simulated sOPRF uses the half-cost theory shortcut.
    const u64 fallbackDIdgSenderSoprfSlots = static_cast<u64>(numElements) * dimension * dIdgPrefixesSize;
    const u64 dIdgSenderSoprfSlots =
        (localMapDIDG && measuredEcssOps != 0) ? measuredEcssOps : fallbackDIdgSenderSoprfSlots;
    const u64 dIdgTheorySoprfSlots = (dIdgSenderSoprfSlots + receiverSoprfNum + 1) / 2;
    const u64 outerSoprfSlots = protocol.extraSoprfSlots
        ? static_cast<u64>(receiverOutput.size()) * 2 * dimension * outerPrefixesSize * (pNorm + 1)
        : 0;
    const u64 totalTheorySoprfSlots = dIdgTheorySoprfSlots + outerSoprfSlots;
    const u64 fallbackIdealEcssOps = localMapDIDG
        ? dIdgSenderSoprfSlots
        : static_cast<u64>(numElements) * dimension * dIdgPrefixesSize + receiverSoprfNum;
    const u64 idealEcssOps = measuredEcssOps == 0 ? fallbackIdealEcssOps : measuredEcssOps;
    const double measuredSoprfMs = std::max(senderSoprfStats.elapsedMs(), receiverSoprfStats.elapsedMs());
    const double measuredSoprfMb = ((senderSoprfStats.bytes() + receiverSoprfStats.bytes()) / 2.0) / 1024.0 / 1024.0;
    const double measuredEcssMs = std::max(senderEcssStats.elapsedMs(), receiverEcssStats.elapsedMs());
    const double measuredEcssMb = ((senderEcssStats.bytes() + receiverEcssStats.bytes()) / 2.0) / 1024.0 / 1024.0;
    const double theorySoprfMs = static_cast<double>(totalTheorySoprfSlots) * 7.1 / 1000.0;
    const double theoryEcssMs = static_cast<double>(idealEcssOps) * 10.0 / 1000.0;
    const double theorySoprfMb = (static_cast<double>(totalTheorySoprfSlots) * 1174.0 / 8.0) / 1024.0 / 1024.0;
    const double theoryEcssMb = (static_cast<double>(idealEcssOps) * 610.0 / 8.0) / 1024.0 / 1024.0;
    result.milliseconds = std::max(0.0, rawMilliseconds - measuredSoprfMs - measuredEcssMs) + theorySoprfMs + theoryEcssMs;
    result.megabytes = std::max(0.0, rawMegabytes - measuredSoprfMb - measuredEcssMb) + theorySoprfMb + theoryEcssMb;
    result.rawMilliseconds = rawMilliseconds;
    result.rawMegabytes = rawMegabytes;
    result.measuredSoprfMs = measuredSoprfMs;
    result.measuredSoprfMegabytes = measuredSoprfMb;
    result.measuredEcssMs = measuredEcssMs;
    result.measuredEcssMegabytes = measuredEcssMb;
    result.theorySoprfMs = theorySoprfMs;
    result.theorySoprfMegabytes = theorySoprfMb;
    result.theoryEcssMs = theoryEcssMs;
    result.theoryEcssMegabytes = theoryEcssMb;
    result.dIdgSenderSoprfSlots = dIdgSenderSoprfSlots;
    result.dIdgTheorySoprfSlots = dIdgTheorySoprfSlots;
    result.outerSoprfSlots = outerSoprfSlots;
    result.totalTheorySoprfSlots = totalTheorySoprfSlots;
    result.idealEcssOps = idealEcssOps;
    result.measuredSoprfSlots = senderSoprfStats.slots + receiverSoprfStats.slots;
    result.measuredEcssOps = measuredEcssOps;
    result.receiverSoprfSlots = receiverSoprfNum;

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

RunResult finishResult(const ProtocolCase &protocol,
                       double rawMilliseconds,
                       double rawMegabytes,
                       const simulate_soprf::Stats &soprfStats,
                       const simulate_ecss::Stats &ecssStats,
                       u32 numElements,
                       u32 dimension,
                       u32 delta,
                       u32 pNorm,
                       u64 receiverSoprfNum,
                       const std::vector<u64> &receiverOutput,
                       const PreparedInput &prepared,
                       InputMode inputMode,
                       bool checkCorrectness)
{
    RunResult result;
    const u64 measuredEcssOps = ecssStats.ops;
    const bool localMapDIDG = currentDIDGMode() == DIdgMode::LocalMap;
    const bool useSparsePrefix = sep_lp::useSparsePrefix();
    const u32 dIdgPrefixesSize = useSparsePrefix ? prefix_sparse_size(delta) : fullPrefixSize(delta);
    const u32 outerPrefixesSize = sep_lp::coordinatePrefixSize(delta);
    const u64 fallbackDIdgSenderSoprfSlots = static_cast<u64>(numElements) * dimension * dIdgPrefixesSize;
    const u64 dIdgSenderSoprfSlots =
        (localMapDIDG && measuredEcssOps != 0) ? measuredEcssOps : fallbackDIdgSenderSoprfSlots;
    const u64 dIdgTheorySoprfSlots = (dIdgSenderSoprfSlots + receiverSoprfNum + 1) / 2;
    const u64 outerSoprfSlots = protocol.extraSoprfSlots
        ? static_cast<u64>(receiverOutput.size()) * 2 * dimension * outerPrefixesSize * (pNorm + 1)
        : 0;
    const u64 totalTheorySoprfSlots = dIdgTheorySoprfSlots + outerSoprfSlots;
    const u64 fallbackIdealEcssOps = localMapDIDG
        ? dIdgSenderSoprfSlots
        : static_cast<u64>(numElements) * dimension * dIdgPrefixesSize + receiverSoprfNum;
    const u64 idealEcssOps = measuredEcssOps == 0 ? fallbackIdealEcssOps : measuredEcssOps;
    const double measuredSoprfMs = soprfStats.elapsedMs();
    const double measuredSoprfMb = soprfStats.bytes() / 1024.0 / 1024.0;
    const double measuredEcssMs = ecssStats.elapsedMs();
    const double measuredEcssMb = ecssStats.bytes() / 1024.0 / 1024.0;
    const double theorySoprfMs = static_cast<double>(totalTheorySoprfSlots) * 7.1 / 1000.0;
    const double theoryEcssMs = static_cast<double>(idealEcssOps) * 10.0 / 1000.0;
    const double theorySoprfMb = (static_cast<double>(totalTheorySoprfSlots) * 1174.0 / 8.0) / 1024.0 / 1024.0;
    const double theoryEcssMb = (static_cast<double>(idealEcssOps) * 610.0 / 8.0) / 1024.0 / 1024.0;

    result.milliseconds = std::max(0.0, rawMilliseconds - measuredSoprfMs - measuredEcssMs) + theorySoprfMs + theoryEcssMs;
    result.megabytes = std::max(0.0, rawMegabytes - measuredSoprfMb - measuredEcssMb) + theorySoprfMb + theoryEcssMb;
    result.rawMilliseconds = rawMilliseconds;
    result.rawMegabytes = rawMegabytes;
    result.measuredSoprfMs = measuredSoprfMs;
    result.measuredSoprfMegabytes = measuredSoprfMb;
    result.measuredEcssMs = measuredEcssMs;
    result.measuredEcssMegabytes = measuredEcssMb;
    result.theorySoprfMs = theorySoprfMs;
    result.theorySoprfMegabytes = theorySoprfMb;
    result.theoryEcssMs = theoryEcssMs;
    result.theoryEcssMegabytes = theoryEcssMb;
    result.dIdgSenderSoprfSlots = dIdgSenderSoprfSlots;
    result.dIdgTheorySoprfSlots = dIdgTheorySoprfSlots;
    result.outerSoprfSlots = outerSoprfSlots;
    result.totalTheorySoprfSlots = totalTheorySoprfSlots;
    result.idealEcssOps = idealEcssOps;
    result.measuredSoprfSlots = soprfStats.slots;
    result.measuredEcssOps = measuredEcssOps;
    result.receiverSoprfSlots = receiverSoprfNum;

    std::vector<u64> observedValues = nonAbortOutputValues(receiverOutput);
    result.matches = observedValues.size();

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
    Socket chl = coproto::asioConnect("localhost:" + std::to_string(PORT + 303), role);

    std::vector<u64> output;
    u64 receiverSoprfNum = 0;
    simulate_soprf::Stats soprfStats;
    simulate_ecss::Stats ecssStats;
    std::vector<u64> &partyInput = role == 0 ? prepared.senderInput : prepared.receiverInput;

    const auto begin = std::chrono::steady_clock::now();
    protocol.fn(role, numElements, numElements, dimension, delta, pNorm, partyInput, chl, output, receiverSoprfNum, &soprfStats, &ecssStats);
    const auto end = std::chrono::steady_clock::now();
    coproto::sync_wait(chl.flush());

    const double rawMilliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
    const double rawMegabytes = (chl.bytesSent() + chl.bytesReceived()) / 1024.0 / 1024.0;
    RunResult result = finishResult(protocol,
                                    rawMilliseconds,
                                    rawMegabytes,
                                    soprfStats,
                                    ecssStats,
                                    numElements,
                                    dimension,
                                    delta,
                                    pNorm,
                                    receiverSoprfNum,
                                    output,
                                    prepared,
                                    inputMode,
                                    checkCorrectness && role == 1);
    coproto::sync_wait(chl.close());
    return result;
}

void accumulateResult(RunResult &total, const RunResult &value)
{
    total.milliseconds += value.milliseconds;
    total.megabytes += value.megabytes;
    total.rawMilliseconds += value.rawMilliseconds;
    total.rawMegabytes += value.rawMegabytes;
    total.measuredSoprfMs += value.measuredSoprfMs;
    total.measuredSoprfMegabytes += value.measuredSoprfMegabytes;
    total.measuredEcssMs += value.measuredEcssMs;
    total.measuredEcssMegabytes += value.measuredEcssMegabytes;
    total.theorySoprfMs += value.theorySoprfMs;
    total.theorySoprfMegabytes += value.theorySoprfMegabytes;
    total.theoryEcssMs += value.theoryEcssMs;
    total.theoryEcssMegabytes += value.theoryEcssMegabytes;
    total.dIdgSenderSoprfSlots += value.dIdgSenderSoprfSlots;
    total.dIdgTheorySoprfSlots += value.dIdgTheorySoprfSlots;
    total.outerSoprfSlots += value.outerSoprfSlots;
    total.totalTheorySoprfSlots += value.totalTheorySoprfSlots;
    total.idealEcssOps += value.idealEcssOps;
    total.measuredSoprfSlots += value.measuredSoprfSlots;
    total.measuredEcssOps += value.measuredEcssOps;
    total.receiverSoprfSlots += value.receiverSoprfSlots;
}

const std::vector<ProtocolCase> &protocolCases()
{
    static const std::vector<ProtocolCase> cases = {
        {1, "lp_sep_opprf_ecips_ps_ifmat", L_P_FPSI_separate_two, false},
        {2, "lp_sep_opprf_ecips_ssifmat_ps", L_P_FPSI_separate, false},
        {3, "lp_sep_soprf_ecips", L_P_FPSI_separate_three, true},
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
    const bool profile = cmd.isSet("profile");
    const DIdgMode didgMode = parseDIDGMode(cmd.getOr("didg", std::string("localmap")));
    sep_lp::setUseSparsePrefix(sep_lp::parsePrefixMode(cmd.getOr("prefix", std::string("sparse"))));
    const bool twoProcessMode = cmd.isSet("r");
    const u32 role = cmd.getOr("r", 0);
    log_delta::opprf::setBackend(log_delta::opprf::Backend::RsOpprf);
    setDIDGMode(didgMode);

    if (interSize > numElements) {
        std::cerr << "Invalid parameters: -s must be <= set size." << std::endl;
        return 1;
    }
    if (pNorm == 0) {
        std::cerr << "Invalid parameters: -p must be >= 1." << std::endl;
        return 1;
    }
    if (twoProcessMode && role > 1) {
        std::cerr << "Invalid parameters: -r must be 0 or 1." << std::endl;
        return 1;
    }
    if (twoProcessMode && selectedProtocol == 0) {
        std::cerr << "Two-process mode requires a single -proto value: 1/2/3." << std::endl;
        return 1;
    }

    std::cout << "separate L_p protocols" << std::endl;
    std::cout << "m=" << numElements
              << ", s=" << interSize
              << ", d=" << dimension
              << ", delta=" << delta
              << ", p=" << pNorm
              << ", input=" << inputModeName(inputMode)
              << ", didg=" << dIDGModeName(didgMode)
              << ", prefix=" << sep_lp::prefixModeName()
              << (twoProcessMode ? ", mode=two-process" : ", mode=makePair")
              << (twoProcessMode ? ", role=" : "")
              << (twoProcessMode ? std::to_string(role) : "")
              << ", reps=" << reps
              << ", warmup=" << warmup << std::endl;

    bool ranAny = false;
    for (const auto &protocol : protocolCases()) {
        if (selectedProtocol != 0 && selectedProtocol != protocol.id) {
            continue;
        }

        ranAny = true;
        if (twoProcessMode) {
            for (u32 i = 0; i < warmup; ++i) {
                runOnceNetwork(protocol, role, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
            }

            RunResult total;
            u64 lastMatches = 0;
            for (u32 i = 0; i < reps; ++i) {
                RunResult result = runOnceNetwork(protocol, role, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
                accumulateResult(total, result);
                lastMatches = result.matches;
            }

            if (role == 1) {
                std::cout << std::fixed << std::setprecision(3)
                          << protocol.name
                          << " time_ms=" << (total.milliseconds / reps)
                          << " comm_MB=" << (total.megabytes / reps)
                          << " matches=" << lastMatches;

                if (!noCheck) {
                    std::cout << " [SUCCESS]";
                }
                std::cout << std::endl;
            }
            continue;
        }

        for (u32 i = 0; i < warmup; ++i) {
            runOnce(protocol, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
        }

        RunResult total;
        u64 lastMatches = 0;
        for (u32 i = 0; i < reps; ++i) {
            RunResult result = runOnce(protocol, numElements, interSize, dimension, delta, pNorm, inputMode, !noCheck);
            accumulateResult(total, result);
            lastMatches = result.matches;
        }

        std::cout << std::fixed << std::setprecision(3)
                  << protocol.name
                  << " time_ms=" << (total.milliseconds / reps)
                  << " comm_MB=" << (total.megabytes / reps)
                  << " matches=" << lastMatches;

        if (!noCheck) {
            std::cout << " [SUCCESS]";
        }
        std::cout << std::endl;
        if (profile) {
            std::cout << "  profile"
                      << " raw_ms=" << (total.rawMilliseconds / reps)
                      << " raw_comm_MB=" << (total.rawMegabytes / reps)
                      << " measured_soprf_ms=" << (total.measuredSoprfMs / reps)
                      << " measured_soprf_MB=" << (total.measuredSoprfMegabytes / reps)
                      << " measured_ecss_ms=" << (total.measuredEcssMs / reps)
                      << " measured_ecss_MB=" << (total.measuredEcssMegabytes / reps)
                      << " theory_soprf_ms=" << (total.theorySoprfMs / reps)
                      << " theory_soprf_MB=" << (total.theorySoprfMegabytes / reps)
                      << " theory_ecss_ms=" << (total.theoryEcssMs / reps)
                      << " theory_ecss_MB=" << (total.theoryEcssMegabytes / reps)
                      << " dIDG_sender_soprf_slots=" << (static_cast<double>(total.dIdgSenderSoprfSlots) / reps)
                      << " dIDG_theory_soprf_slots=" << (static_cast<double>(total.dIdgTheorySoprfSlots) / reps)
                      << " outer_soprf_slots=" << (static_cast<double>(total.outerSoprfSlots) / reps)
                      << " total_theory_soprf_slots=" << (static_cast<double>(total.totalTheorySoprfSlots) / reps)
                      << " measured_soprf_slots=" << (static_cast<double>(total.measuredSoprfSlots) / reps)
                      << " measured_ecss_ops=" << (static_cast<double>(total.measuredEcssOps) / reps)
                      << " receiver_soprf_slots=" << (static_cast<double>(total.receiverSoprfSlots) / reps)
                      << " ideal_ecss_ops=" << (static_cast<double>(total.idealEcssOps) / reps)
                      << std::endl;
        }
    }

    if (!ranAny) {
        std::cerr << "Unknown -proto value. Use 0 for all, or 1/2/3." << std::endl;
        return 1;
    }

    return 0;
}
