#include "prefix_operation/prefix_operation_u64.h"

#include <cryptoTools/Crypto/PRNG.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

u64 absDiff(u64 lhs, u64 rhs)
{
    return lhs > rhs ? lhs - rhs : rhs - lhs;
}

u64 shifted(u64 base, i64 offset)
{
    return offset >= 0 ? base + static_cast<u64>(offset) : base - static_cast<u64>(-offset);
}

u64 intersectionCount(const std::vector<block> &lhs, const std::vector<block> &rhs)
{
    u64 count = 0;
    for (const auto &a : lhs) {
        for (const auto &b : rhs) {
            if (a == b) {
                ++count;
            }
        }
    }
    return count;
}

u64 fullHitCount(u64 x, u64 y, u32 delta)
{
    std::vector<block> path;
    std::vector<block> interval;
    const u64 fullSize = static_cast<u64>(std::floor(std::log2(2 * delta + 1)) + 1);
    prefix_path_plus(x, fullSize, path);
    prefix_trie(y - delta, y + delta, interval);
    return intersectionCount(path, interval);
}

u64 sparseHitCount(u64 x, u64 y, u32 delta)
{
    std::vector<block> path;
    std::vector<block> interval;
    prefix_path_sparse(x, delta, path);
    prefix_trie_sparse(y - delta, y + delta, delta, interval);
    return intersectionCount(path, interval);
}

u64 fullLpCoordinateHitCount(u64 x, u64 y, u32 delta, u32 sigma)
{
    std::vector<block> path;
    std::vector<block> interval;
    const u64 fullSize = static_cast<u64>(std::floor(std::log2(delta + 1)) + 1);
    prefix_path_plus(x, fullSize, path);
    if (sigma == 0) {
        prefix_trie(y - delta, y, interval);
    } else {
        prefix_trie(y + 1, y + delta, interval);
    }
    return intersectionCount(path, interval);
}

u64 sparseLpCoordinateHitCount(u64 x, u64 y, u32 delta, u32 sigma)
{
    std::vector<block> path;
    std::vector<block> interval;
    prefix_path_sparse_lp_coordinate(x, delta, path);
    if (sigma == 0) {
        prefix_trie_sparse_lp_coordinate(y - delta, y, delta, interval);
    } else {
        prefix_trie_sparse_lp_coordinate(y + 1, y + delta, delta, interval);
    }
    return intersectionCount(path, interval);
}

void checkCase(u64 x, u64 y, u32 delta, const std::string &label)
{
    const bool expected = absDiff(x, y) <= delta;
    const u64 fullHits = fullHitCount(x, y, delta);
    const u64 sparseHits = sparseHitCount(x, y, delta);

    if ((fullHits > 0) != expected) {
        throw std::runtime_error(label + ": full prefix predicate mismatch");
    }
    if ((sparseHits > 0) != expected) {
        throw std::runtime_error(label + ": sparse prefix predicate mismatch");
    }
    if (fullHits > 1) {
        throw std::runtime_error(label + ": full prefix has multiple hits");
    }
    if (sparseHits > 1) {
        throw std::runtime_error(label + ": sparse prefix has multiple hits");
    }
}

void checkLpCoordinateCase(u64 x, u64 y, u32 delta, const std::string &label)
{
    const bool sigma0Expected = x <= y && y - x <= delta;
    const bool sigma1Expected = x > y && x - y <= delta;

    for (u32 sigma = 0; sigma < 2; ++sigma) {
        const bool expected = sigma == 0 ? sigma0Expected : sigma1Expected;
        const u64 fullHits = fullLpCoordinateHitCount(x, y, delta, sigma);
        const u64 sparseHits = sparseLpCoordinateHitCount(x, y, delta, sigma);

        if ((fullHits > 0) != expected) {
            throw std::runtime_error(label + ": full Lp coordinate prefix predicate mismatch");
        }
        if ((sparseHits > 0) != expected) {
            throw std::runtime_error(label + ": sparse Lp coordinate prefix predicate mismatch");
        }
        if (fullHits > 1) {
            throw std::runtime_error(label + ": full Lp coordinate prefix has multiple hits");
        }
        if (sparseHits > 1) {
            throw std::runtime_error(label + ": sparse Lp coordinate prefix has multiple hits");
        }
    }
}

void runDelta(u32 delta)
{
    const u64 spacing = static_cast<u64>(delta) * 8 + 4096;
    const u64 baseStart = (1ULL << 32) + spacing * 17;

    std::vector<i64> offsets = {
        0,
        static_cast<i64>(delta),
        -static_cast<i64>(delta),
        static_cast<i64>(delta) + 1,
        -static_cast<i64>(delta) - 1,
        static_cast<i64>(delta) / 2 + 1,
        -(static_cast<i64>(delta) / 2 + 1),
        static_cast<i64>(2 * delta + 3),
        -static_cast<i64>(2 * delta + 3),
    };

    for (u64 i = 0; i < 512; ++i) {
        const u64 y = baseStart + i * spacing;
        for (i64 offset : offsets) {
            checkCase(shifted(y, offset), y, delta, "boundary delta=" + std::to_string(delta));
            checkLpCoordinateCase(shifted(y, offset), y, delta, "boundary-lp delta=" + std::to_string(delta));
        }
    }

    PRNG prng(block(delta, 0x5eed1234));
    for (u64 i = 0; i < 4096; ++i) {
        const u64 y = baseStart + (prng.get<u64>() % (spacing * 512));
        const i64 signedOffset = static_cast<i64>(prng.get<u64>() % (4 * delta + 5)) - static_cast<i64>(2 * delta + 2);
        checkCase(shifted(y, signedOffset), y, delta, "random-near delta=" + std::to_string(delta));
        checkLpCoordinateCase(shifted(y, signedOffset), y, delta, "random-near-lp delta=" + std::to_string(delta));

        const u64 farX = baseStart + spacing * 2048 + (prng.get<u64>() % (spacing * 512));
        checkCase(farX, y, delta, "random-far delta=" + std::to_string(delta));
        checkLpCoordinateCase(farX, y, delta, "random-far-lp delta=" + std::to_string(delta));
    }
}

} // namespace

int main()
{
    for (u32 delta : {16u, 32u, 64u, 128u, 256u}) {
        runDelta(delta);
    }

    std::cout << "prefix_invariant [SUCCESS]" << std::endl;
    return 0;
}
