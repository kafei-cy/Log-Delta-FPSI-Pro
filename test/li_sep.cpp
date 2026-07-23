#include "separate/l_infty_separate_protocol_one.h"
#include "separate/l_infty_separate_protocol_two.h"
#include "separate/l_infty_separate_protocol_three.h"
#include "separate/l_infty_separate_protocol_four.h"
#include "separate/l_infty_separate_protocol_five.h"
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

using ProtocolFn = void (*)(u32, u32, u32, u32, u32, std::vector<u64> &, Socket &, std::vector<u64> &, u64 &, soprf_runtime::Stats *, ecss_runtime::Stats *);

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
    FuzzyPositive,
    FuzzyNegative,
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
    if (mode == "exact") return InputMode::Exact;
    if (mode == "fuzzy") return InputMode::Fuzzy;
    if (mode == "fuzzy_pos" || mode == "fuzzy_positive") return InputMode::FuzzyPositive;
    if (mode == "fuzzy_neg" || mode == "fuzzy_negative") return InputMode::FuzzyNegative;
    if (mode == "boundary") return InputMode::Boundary;
    if (mode == "mixed") return InputMode::Mixed;
    throw std::runtime_error("unknown -input mode: " + mode);
}

const char *inputModeName(InputMode mode)
{
    switch (mode) {
    case InputMode::Exact: return "exact";
    case InputMode::Fuzzy: return "fuzzy";
    case InputMode::FuzzyPositive: return "fuzzy_pos";
    case InputMode::FuzzyNegative: return "fuzzy_neg";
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

u64 shifted(u64 base, i64 offset)
{
    return offset >= 0 ? base + static_cast<u64>(offset) : base - static_cast<u64>(-offset);
}

void fillPoint(std::vector<u64> &input, u64 item, u32 dimension, u64 base, u64 spacing)
{
    for (u32 k = 0; k < dimension; ++k) {
        input[item * dimension + k] = base + static_cast<u64>(k) * (spacing / 8 + 1);
    }
}

i64 fuzzyOffset(u64 item, u32 dim, u32 delta)
{
    if (delta == 0) return 0;
    const u64 magnitude = 1 + ((item + dim) % delta);
    return ((item + dim) & 1) ? static_cast<i64>(magnitude) : -static_cast<i64>(magnitude);
}

i64 fuzzyPositiveOffset(u64 item, u32 dim, u32 delta)
{
    if (delta == 0) return 0;
    return static_cast<i64>(1 + ((item + dim) % delta));
}

i64 fuzzyNegativeOffset(u64 item, u32 dim, u32 delta)
{
    if (delta == 0) return 0;
    return -static_cast<i64>(1 + ((item + dim) % delta));
}

i64 boundaryOffset(u64 item, u32 dim, u32 delta)
{
    if (delta == 0) return 0;
    return ((item + dim) & 1) ? static_cast<i64>(delta) : -static_cast<i64>(delta);
}

void makeReceiverNearSender(std::vector<u64> &receiverInput,
                            const std::vector<u64> &senderInput,
                            u64 item,
                            u32 dimension,
                            i64 (*offsetFn)(u64, u32, u32),
                            u32 delta)
{
    for (u32 k = 0; k < dimension; ++k) {
        const u64 senderValue = senderInput[item * dimension + k];
        receiverInput[item * dimension + k] = shifted(senderValue, offsetFn(item, k, delta));
    }
}

PreparedInput makeStructuredInput(u32 numElements, u32 interSize, u32 dimension, u32 delta, InputMode mode)
{
    const u64 spacing = static_cast<u64>(delta) * 8 + 4096;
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
            makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, fuzzyOffset, delta);
        } else if (mode == InputMode::FuzzyPositive) {
            makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, fuzzyPositiveOffset, delta);
        } else if (mode == InputMode::FuzzyNegative) {
            makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, fuzzyNegativeOffset, delta);
        } else if (mode == InputMode::Boundary) {
            makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, boundaryOffset, delta);
        } else {
            if (i % 3 == 0) {
                makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, [](u64, u32, u32) -> i64 { return 0; }, delta);
            } else if (i % 3 == 1) {
                makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, fuzzyOffset, delta);
            } else {
                makeReceiverNearSender(prepared.receiverInput, prepared.senderInput, i, dimension, boundaryOffset, delta);
            }
        }
        prepared.expectedOutputValues.push_back(prepared.senderInput[static_cast<u64>(i) * dimension]);
    }

    const u32 falseStart = interSize;
    const u32 falseCount = std::min<u32>(interSize, numElements > falseStart ? numElements - falseStart : 0);
    for (u32 i = 0; i < falseCount; ++i) {
        const u32 item = falseStart + i;
        for (u32 k = 0; k < dimension; ++k) {
            prepared.receiverInput[static_cast<u64>(item) * dimension + k] =
                prepared.senderInput[static_cast<u64>(item) * dimension + k] + static_cast<u64>(delta) + 1;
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

u32 fullPrefixSize(u32 delta)
{
    return std::floor(std::log2(2 * delta + 1)) + 1;
}

RunResult runOnce(const ProtocolCase &protocol,
                  u32 numElements,
                  u32 interSize,
                  u32 dimension,
                  u32 delta,
                  InputMode inputMode,
                  bool checkCorrectness)
{
    PreparedInput prepared = makePreparedInput(numElements, interSize, dimension, delta, inputMode);
    auto sockets = coproto::AsioSocket::makePair();

    std::vector<u64> senderOutput;
    std::vector<u64> receiverOutput;
    u64 senderSoprfNum = 0;
    u64 receiverSoprfNum = 0;
    soprf_runtime::Stats senderSoprfStats;
    soprf_runtime::Stats receiverSoprfStats;
    ecss_runtime::Stats senderEcssStats;
    ecss_runtime::Stats receiverEcssStats;
    std::exception_ptr senderError;
    std::exception_ptr receiverError;

    const auto begin = std::chrono::steady_clock::now();
    std::thread senderThread([&] {
        try {
            protocol.fn(0, numElements, numElements, dimension, delta, prepared.senderInput, sockets[0], senderOutput, senderSoprfNum, &senderSoprfStats, &senderEcssStats);
        } catch (...) {
            senderError = std::current_exception();
        }
    });

    std::thread receiverThread([&] {
        try {
            protocol.fn(1, numElements, numElements, dimension, delta, prepared.receiverInput, sockets[1], receiverOutput, receiverSoprfNum, &receiverSoprfStats, &receiverEcssStats);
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
    const u32 dIdgPrefixesSize = localMapDIDG ? prefix_sparse_size(delta) : fullPrefixSize(delta);
    const u32 outerPrefixesSize = prefix_sparse_size(delta);
    // Only dIDG's sOPRF metric uses the half-cost shortcut.
    const u64 fallbackDIdgSenderSoprfSlots = static_cast<u64>(numElements) * dimension * dIdgPrefixesSize;
    const u64 dIdgSenderSoprfSlots =
        (localMapDIDG && measuredEcssOps != 0) ? measuredEcssOps : fallbackDIdgSenderSoprfSlots;
    const u64 dIdgTheorySoprfSlots = (dIdgSenderSoprfSlots + receiverSoprfNum + 1) / 2;
    const u64 outerSoprfSlots = protocol.extraSoprfSlots
        ? static_cast<u64>(receiverOutput.size()) * dimension * outerPrefixesSize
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

RunResult runOnceNetwork(const ProtocolCase &protocol,
                         u32 role,
                         u32 numElements,
                         u32 interSize,
                         u32 dimension,
                         u32 delta,
                         InputMode inputMode,
                         bool checkCorrectness)
{
    PreparedInput prepared = makePreparedInput(numElements, interSize, dimension, delta, inputMode);
    Socket chl = coproto::asioConnect("localhost:" + std::to_string(PORT + 302), role);

    std::vector<u64> output;
    u64 receiverSoprfNum = 0;
    soprf_runtime::Stats soprfStats;
    ecss_runtime::Stats ecssStats;
    std::vector<u64> &partyInput = role == 0 ? prepared.senderInput : prepared.receiverInput;

    const auto begin = std::chrono::steady_clock::now();
    protocol.fn(role, numElements, numElements, dimension, delta, partyInput, chl, output, receiverSoprfNum, &soprfStats, &ecssStats);
    const auto end = std::chrono::steady_clock::now();
    coproto::sync_wait(chl.flush());

    const double rawMilliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
    const double rawMegabytes = (chl.bytesSent() + chl.bytesReceived()) / 1024.0 / 1024.0;
    RunResult result;
    const u64 measuredEcssOps = ecssStats.ops;
    const bool localMapDIDG = currentDIDGMode() == DIdgMode::LocalMap;
    const u32 dIdgPrefixesSize = localMapDIDG ? prefix_sparse_size(delta) : fullPrefixSize(delta);
    const u32 outerPrefixesSize = prefix_sparse_size(delta);
    const u64 fallbackDIdgSenderSoprfSlots = static_cast<u64>(numElements) * dimension * dIdgPrefixesSize;
    const u64 dIdgSenderSoprfSlots =
        (localMapDIDG && measuredEcssOps != 0) ? measuredEcssOps : fallbackDIdgSenderSoprfSlots;
    const u64 dIdgTheorySoprfSlots = (dIdgSenderSoprfSlots + receiverSoprfNum + 1) / 2;
    const u64 outerSoprfSlots = protocol.extraSoprfSlots
        ? static_cast<u64>(output.size()) * dimension * outerPrefixesSize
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

    std::vector<u64> observedValues = nonAbortOutputValues(output);
    result.matches = observedValues.size();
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
        {1, "li_sep_opprf_ecs_sspeqt_ps", L_Infty_FPSI_separate, false},
        {2, "li_sep_opprf_ecs_ps_peqt", L_Infty_FPSI_separate_two, false},
        {3, "li_sep_opprf_and", L_Infty_FPSI_separate_three, false},
        {4, "li_sep_soprf_ecss", L_Infty_FPSI_separate_four, true},
        {5, "li_sep_soprf_and", L_Infty_FPSI_separate_five, true},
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
    const u32 selectedProtocol = cmd.getOr("proto", 0);
    const u32 reps = std::max<u32>(1, cmd.getOr("reps", 1));
    const u32 warmup = cmd.getOr("warmup", 0);
    const InputMode inputMode = parseInputMode(cmd.getOr("input", std::string("exact")));
    const bool noCheck = cmd.isSet("nc");
    const bool makePairMode = cmd.isSet("makePair");
    const bool hasRole = cmd.isSet("r");
    const u32 role = cmd.getOr("r", 0);
    const DIdgMode didgMode = parseDIDGMode(cmd.getOr("didg", std::string("localmap")));
    log_delta::opprf::setBackend(log_delta::opprf::Backend::RsOpprf);
    setDIDGMode(didgMode);

    if (interSize > numElements) {
        std::cerr << "Invalid parameters: -s must be <= set size." << std::endl;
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
        std::cerr << "Two-process mode requires a single -proto value: 1/2/3/4/5." << std::endl;
        return 1;
    }

    std::cout << "separate L_infty protocols" << std::endl;
    std::cout << "m=" << numElements
              << ", s=" << interSize
              << ", d=" << dimension
              << ", delta=" << delta
              << ", input=" << inputModeName(inputMode)
              << ", didg=" << dIDGModeName(didgMode)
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
        if (!makePairMode) {
            for (u32 i = 0; i < warmup; ++i) {
                runOnceNetwork(protocol, role, numElements, interSize, dimension, delta, inputMode, !noCheck);
            }

            RunResult total;
            u64 lastMatches = 0;
            for (u32 i = 0; i < reps; ++i) {
                RunResult result = runOnceNetwork(protocol, role, numElements, interSize, dimension, delta, inputMode, !noCheck);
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
            runOnce(protocol, numElements, interSize, dimension, delta, inputMode, !noCheck);
        }

        RunResult total;
        u64 lastMatches = 0;
        for (u32 i = 0; i < reps; ++i) {
            RunResult result = runOnce(protocol, numElements, interSize, dimension, delta, inputMode, !noCheck);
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
    }

    if (!ranAny) {
        std::cerr << "Unknown -proto value. Use 0 for all in -makePair mode, or 1/2/3/4/5." << std::endl;
        return 1;
    }

    return 0;
}
