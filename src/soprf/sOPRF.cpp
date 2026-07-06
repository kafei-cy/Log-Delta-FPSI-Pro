#include "soprf/sOPRF.h"

#include <algorithm>
#include <array>
#include <stdexcept>

#include <coproto/Common/macoro.h>
#include <cryptoTools/Common/BitIterator.h>
#include <macoro/when_all.h>
#include <secure-join/Defines.h>

namespace {

secJoin::AltModPrf::KeyType fixedTestKey()
{
    return secJoin::AltModPrf::KeyType({
        oc::block(0, 1),
        oc::block(0, 2),
        oc::block(0, 3),
        oc::block(0, 4),
    });
}

std::vector<oc::block> fixedReceiverKeyOts(const secJoin::AltModPrf::KeyType &key)
{
    std::vector<oc::block> rk(secJoin::AltModPrf::KeySize);
    auto *keyBytes = const_cast<oc::u8 *>(reinterpret_cast<const oc::u8 *>(&key));
    for (oc::u64 i = 0; i < secJoin::AltModPrf::KeySize; ++i) {
        rk[i] = oc::block(i, *oc::BitIterator(keyBytes, i));
    }
    return rk;
}

std::vector<std::array<oc::block, 2>> fixedSenderKeyOts()
{
    std::vector<std::array<oc::block, 2>> sk(secJoin::AltModPrf::KeySize);
    for (oc::u64 i = 0; i < secJoin::AltModPrf::KeySize; ++i) {
        sk[i][0] = oc::block(i, 0);
        sk[i][1] = oc::block(i, 1);
    }
    return sk;
}

oc::u64 oleBufferSize()
{
    return std::max<oc::u64>(1024, 1ull << 18);
}

uint64_t normalizeThreadCount(uint64_t numThreads)
{
    return std::max<uint64_t>(1, numThreads);
}

} // namespace

sOPRFSender::sOPRFSender(uint64_t num, uint64_t numThreads, bool useOle, coproto::Socket *socket)
    : num_(num),
      numThreads_(normalizeThreadCount(numThreads)),
      useOle_(useOle),
      socket_(socket),
      prng_(oc::ZeroBlock)
{
    if (socket_ == nullptr) {
        throw std::invalid_argument("sOPRFSender requires a valid socket");
    }

    sender_.mUseMod2F4Ot = !useOle_;

    auto key = fixedTestKey();
    auto rk = fixedReceiverKeyOts(key);

    ole_.init(socket_->fork(), prng_, 0, numThreads_, oleBufferSize(), 0);
    sender_.init(num_, ole_, secJoin::AltModPrfKeyMode::SenderOnly,
                 secJoin::AltModPrfInputMode::ReceiverOnly, key, rk);
}

void sOPRFSender::setup()
{
}

void sOPRFSender::OPRF(std::vector<oc::block> &y0)
{
    if (y0.size() != num_) {
        throw std::invalid_argument("sOPRFSender output size does not match num");
    }

    auto result = coproto::sync_wait(
        coproto::when_all_ready(ole_.start(), sender_.evaluate({}, y0, *socket_, prng_)));
    std::get<0>(result).result();
    std::get<1>(result).result();
}

secJoin::AltModPrf::KeyType sOPRFSender::getKey() const
{
    return sender_.getKey();
}

sOPRFReceiver::sOPRFReceiver(uint64_t num, uint64_t numThreads, bool useOle, coproto::Socket *socket)
    : num_(num),
      numThreads_(normalizeThreadCount(numThreads)),
      useOle_(useOle),
      socket_(socket),
      prng_(oc::OneBlock)
{
    if (socket_ == nullptr) {
        throw std::invalid_argument("sOPRFReceiver requires a valid socket");
    }

    receiver_.mUseMod2F4Ot = !useOle_;

    auto sk = fixedSenderKeyOts();

    ole_.init(socket_->fork(), prng_, 1, numThreads_, oleBufferSize(), 0);
    receiver_.init(num_, ole_, secJoin::AltModPrfKeyMode::SenderOnly,
                   secJoin::AltModPrfInputMode::ReceiverOnly, {}, sk);
}

void sOPRFReceiver::setup()
{
}

void sOPRFReceiver::OPRF(std::vector<oc::block> &x, std::vector<oc::block> &y1)
{
    if (x.size() != num_ || y1.size() != num_) {
        throw std::invalid_argument("sOPRFReceiver input/output size does not match num");
    }

    auto result = coproto::sync_wait(
        coproto::when_all_ready(ole_.start(), receiver_.evaluate(x, y1, *socket_, prng_)));
    std::get<0>(result).result();
    std::get<1>(result).result();
}
