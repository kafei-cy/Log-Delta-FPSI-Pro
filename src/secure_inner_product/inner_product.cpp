#include "secure_inner_product/inner_product.h"

#include <array>
#include <cstring>
#include <stdexcept>

using namespace osuCrypto;
namespace cp = coproto;

namespace {

u64 low64(const block &value)
{
    return value.mData[0];
}

u64 compressedBytesPerOle()
{
    return 8ULL * (8 + 7 + 6 + 5 + 4 + 3 + 2 + 1);
}

u32 compressedBytesForShift(u32 shift)
{
    return 8 - shift / 8;
}

u64 truncateThenShift(u64 value, u32 shift)
{
    return (value << shift >> shift) << shift;
}

void appendCompressedCorrection(std::vector<u8> &out, u64 value, u32 shift)
{
    const u32 bytes = compressedBytesForShift(shift);
    for (u32 i = 0; i < bytes; ++i) {
        out.push_back(static_cast<u8>((value >> (8 * i)) & 0xFF));
    }
}

u64 readCompressedCorrection(const std::vector<u8> &in, u64 &offset, u32 shift)
{
    const u32 bytes = compressedBytesForShift(shift);
    if (offset + bytes > in.size()) {
        throw std::runtime_error("compressed OLE correction is truncated");
    }

    u64 value = 0;
    for (u32 i = 0; i < bytes; ++i) {
        value |= static_cast<u64>(in[offset++]) << (8 * i);
    }
    return value;
}

void validateInnerProductShape(u64 dimension, u64 numOLEs, u64 inputSize)
{
    if (dimension == 0) {
        throw std::runtime_error("inner product dimension must be positive");
    }
    if (inputSize != numOLEs) {
        throw std::runtime_error("inner product input size does not match numOLEs");
    }
    if (numOLEs % dimension != 0) {
        throw std::runtime_error("numOLEs must be divisible by inner product dimension");
    }
}

void compressedOleSender(bool verbose, const std::vector<u64> &a_vec, Socket &sock, std::vector<u64> &senderProductShares)
{
    PRNG prng(sysRandomSeed());
    SilentOtExtSender sender;
    sender.mDebug = verbose;
    sender.mMultType = MultType::Tungsten;

    const u64 numOLEs = a_vec.size();
    const u64 totalOTs = numOLEs * 64;
    sender.configure(totalOTs);
    coproto::sync_wait(sender.genSilentBaseOts(prng, sock));

    std::vector<std::array<block, 2>> randomMessages(totalOTs);
    coproto::sync_wait(sender.send(randomMessages, prng, sock));

    senderProductShares.assign(numOLEs, 0);
    std::vector<u8> compressedCorrections;
    compressedCorrections.reserve(numOLEs * compressedBytesPerOle());

    for (u64 j = 0; j < numOLEs; ++j) {
        u64 share = 0;
        for (u32 bit = 0; bit < 64; ++bit) {
            const u64 index = j * 64 + bit;
            const u64 m0 = low64(randomMessages[index][0]);
            const u64 m1 = low64(randomMessages[index][1]);
            const u64 correction = truncateThenShift(m1 ^ (m0 + a_vec[j]), bit) >> bit;
            appendCompressedCorrection(compressedCorrections, correction, bit);
            share += 0 - truncateThenShift(m0, bit);
        }
        senderProductShares[j] = share;
    }

    coproto::sync_wait(sock.send(compressedCorrections));
}

void compressedOleReceiver(bool verbose, const std::vector<u64> &x_vec, Socket &sock, std::vector<u64> &receiverProductShares)
{
    PRNG prng(sysRandomSeed());
    SilentOtExtReceiver receiver;
    receiver.mDebug = verbose;
    receiver.mMultType = MultType::Tungsten;

    const u64 numOLEs = x_vec.size();
    const u64 totalOTs = numOLEs * 64;
    receiver.configure(totalOTs);
    coproto::sync_wait(receiver.genSilentBaseOts(prng, sock));

    std::vector<u8> choiceBytes(numOLEs * sizeof(u64));
    for (u64 j = 0; j < numOLEs; ++j) {
        const u64 value = x_vec[j];
        std::memcpy(choiceBytes.data() + j * sizeof(u64), &value, sizeof(u64));
    }
    BitVector choiceBits(choiceBytes.data(), totalOTs);

    std::vector<block> receivedMessages(totalOTs);
    coproto::sync_wait(receiver.receive(choiceBits, receivedMessages, prng, sock));

    std::vector<u8> compressedCorrections;
    coproto::sync_wait(sock.recvResize(compressedCorrections));

    receiverProductShares.assign(numOLEs, 0);
    u64 correctionOffset = 0;
    for (u64 j = 0; j < numOLEs; ++j) {
        u64 share = 0;
        for (u32 bit = 0; bit < 64; ++bit) {
            const u64 index = j * 64 + bit;
            const u64 correction = readCompressedCorrection(compressedCorrections, correctionOffset, bit);
            const u64 received = low64(receivedMessages[index]);
            if (choiceBits[index]) {
                share += truncateThenShift(received ^ correction, bit);
            } else {
                share += truncateThenShift(received, bit);
            }
        }
        receiverProductShares[j] = share;
    }

    if (correctionOffset != compressedCorrections.size()) {
        throw std::runtime_error("compressed OLE correction has trailing bytes");
    }
}

void sumSharesByVector(const std::vector<u64> &shares, u64 dimension, std::vector<u64> &sums)
{
    const u64 numVectors = shares.size() / dimension;
    sums.assign(numVectors, 0);
    for (u64 vectorIdx = 0; vectorIdx < numVectors; ++vectorIdx) {
        u64 sum = 0;
        const u64 base = vectorIdx * dimension;
        for (u64 j = 0; j < dimension; ++j) {
            sum += shares[base + j];
        }
        sums[vectorIdx] = sum;
    }
}

} // namespace

void OLESender(bool verbose, const std::vector<u64> &a_vec, Socket &sock, std::vector<u64> &b_vec)
{
    compressedOleSender(verbose, a_vec, sock, b_vec);
    for (auto &share : b_vec) {
        share = 0 - share;
    }
}

void OLEReceiver(bool verbose, const std::vector<u64> &x_vec, Socket &sock, std::vector<u64> &y_vec)
{
    compressedOleReceiver(verbose, x_vec, sock, y_vec);
}

void InnerProductSender(u32 idx, bool verbose, u64 dimension, u64 numOLEs, const std::vector<u64> &a_vec, Socket &sock, std::vector<u64> &b_vec)
{
    (void)idx;
    validateInnerProductShape(dimension, numOLEs, a_vec.size());

    std::vector<u64> productShares;
    compressedOleSender(verbose, a_vec, sock, productShares);
    sumSharesByVector(productShares, dimension, b_vec);
    coproto::sync_wait(sock.send(b_vec));
}

void InnerProductReceiver(u32 idx, bool verbose, u64 dimension, u64 numOLEs, const std::vector<u64> &x_vec, Socket &sock, std::vector<u64> &inner_product)
{
    (void)idx;
    validateInnerProductShape(dimension, numOLEs, x_vec.size());

    std::vector<u64> productShares;
    compressedOleReceiver(verbose, x_vec, sock, productShares);
    sumSharesByVector(productShares, dimension, inner_product);

    std::vector<u64> senderSums(inner_product.size());
    coproto::sync_wait(sock.recv(senderSums));

    for (u64 i = 0; i < inner_product.size(); ++i) {
        inner_product[i] += senderSums[i];
    }
}
