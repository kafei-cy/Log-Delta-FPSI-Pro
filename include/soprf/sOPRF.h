#pragma once

#include <cstdint>
#include <vector>

#include <coproto/Socket/AsioSocket.h>
#include <cryptoTools/Common/block.h>
#include <secure-join/Prf/AltModPrfProto.h>

class sOPRFSender {
public:
    sOPRFSender(uint64_t num, uint64_t numThreads, bool useOle, coproto::Socket *socket);

    void setup();
    void OPRF(std::vector<oc::block> &y0);

    secJoin::AltModPrf::KeyType getKey() const;

private:
    uint64_t num_;
    uint64_t numThreads_;
    bool useOle_;
    coproto::Socket *socket_;
    oc::PRNG prng_;
    secJoin::AltModWPrfSender sender_;
    secJoin::CorGenerator ole_;
};

class sOPRFReceiver {
public:
    sOPRFReceiver(uint64_t num, uint64_t numThreads, bool useOle, coproto::Socket *socket);

    void setup();
    void OPRF(std::vector<oc::block> &x, std::vector<oc::block> &y1);

private:
    uint64_t num_;
    uint64_t numThreads_;
    bool useOle_;
    coproto::Socket *socket_;
    oc::PRNG prng_;
    secJoin::AltModWPrfReceiver receiver_;
    secJoin::CorGenerator ole_;
};
