#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "cryptoTools/Common/block.h"
#include "cryptoTools/Crypto/AES.h"

namespace Hash {

inline constexpr std::size_t HASH_OUTPUT_LEN = 32;

void cbcEnc(oc::block key, oc::block *data, std::size_t block_len);
void Dedicated_CBCAES(std::uint8_t *input, std::uint8_t *output);

oc::block StringToBlock(const std::string &input);
oc::block BytesToBlock(const std::vector<std::uint8_t> &input);
oc::block BytesToBlock(const std::uint8_t *data, std::size_t size);

int BlockToBytes(const oc::block &value, std::uint8_t *output, std::size_t len);
std::size_t BytesTo64(const std::vector<std::uint8_t> &input);

} // namespace Hash
