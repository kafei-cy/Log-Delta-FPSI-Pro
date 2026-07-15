#include "common/hash.h"

#include <cstring>
#include <iostream>

#include <immintrin.h>

namespace {

oc::block fixedHashKey()
{
    return oc::block(0x234876543381cb45, 0x2746392748636dba);
}

oc::block xorBlock(oc::block lhs, oc::block rhs)
{
    return _mm_xor_si128(lhs, rhs);
}

} // namespace

namespace Hash {

void cbcEnc(oc::block key, oc::block *data, std::size_t block_len)
{
    oc::AES aes;
    aes.setKey(key);
    data[0] = aes.ecbEncBlock(data[0]);
    for (std::size_t i = 1; i < block_len; ++i) {
        data[i] = xorBlock(data[i], data[i - 1]);
        data[i] = aes.ecbEncBlock(data[i]);
    }
}

void Dedicated_CBCAES(std::uint8_t *input, std::uint8_t *output)
{
    oc::block data[2];
    std::memcpy(data, input, 2 * sizeof(oc::block));

    oc::AES aes;
    aes.setKey(fixedHashKey());
    data[0] = aes.ecbEncBlock(data[0]);
    data[1] = xorBlock(data[1], data[0]);
    data[1] = aes.ecbEncBlock(data[1]);

    std::memcpy(output, data, 2 * sizeof(oc::block));
}

oc::block StringToBlock(const std::string &input)
{
    return BytesToBlock(reinterpret_cast<const std::uint8_t *>(input.data()), input.size());
}

oc::block BytesToBlock(const std::vector<std::uint8_t> &input)
{
    return BytesToBlock(input.data(), input.size());
}

oc::block BytesToBlock(const std::uint8_t *data, std::size_t size)
{
    oc::AES aes;
    aes.setKey(fixedHashKey());

    oc::block state = oc::block(0x6a09e667f3bcc908, static_cast<oc::u64>(size));
    for (std::size_t offset = 0; offset < size; offset += sizeof(oc::block)) {
        oc::block chunk = oc::block(0, 0);
        const std::size_t take = std::min<std::size_t>(sizeof(oc::block), size - offset);
        std::memcpy(&chunk, data + offset, take);

        const oc::block domain = oc::block(static_cast<oc::u64>(offset), static_cast<oc::u64>(take));
        chunk = xorBlock(chunk, domain);
        state = aes.ecbEncBlock(xorBlock(state, chunk));
    }

    return aes.ecbEncBlock(xorBlock(state, oc::block(0xbb67ae8584caa73b, static_cast<oc::u64>(size))));
}

int BlockToBytes(const oc::block &value, std::uint8_t *output, std::size_t len)
{
    if (HASH_OUTPUT_LEN < len) {
        std::cerr << "digest is too short for desired length" << std::endl;
        return 0;
    }

    std::uint8_t buffer[HASH_OUTPUT_LEN] = {};
    std::memcpy(buffer, &value, sizeof(oc::block));
    Dedicated_CBCAES(buffer, buffer);
    std::memcpy(output, buffer, len);
    return 1;
}

std::size_t BytesTo64(const std::vector<std::uint8_t> &input)
{
    const oc::block value = BytesToBlock(input);
    std::size_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

} // namespace Hash
