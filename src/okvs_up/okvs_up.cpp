#include "okvs_up/okvs_up.h"

//compress block to u64
//give the bit_width for you values
u64 calc_packed_size(u64 num_blocks, u32 bit_width) {
    return (u64)std::ceil(((double)num_blocks * bit_width) / 64.0);
}


std::vector<u64> pack_okvs(const std::vector<block>& source, u32 bit_width) {

    if (bit_width > 64) throw std::runtime_error("pack_okvs: bit_width must be <= 64");

    if (bit_width == 64) {
        std::vector<u64> dest(source.size());
        for (u64 i = 0; i < source.size(); ++i) {
            dest[i] = source[i].mData[0];
        }
        return dest;
    }
    
    u64 out_size = calc_packed_size(source.size(), bit_width);
    std::vector<u64> dest(out_size, 0);

    u64 mask = (bit_width == 64) ? (u64)-1 : ((u64(1) << bit_width) - 1);
    
    u64 dest_idx = 0;
    u64 bit_offset = 0; 

    for (const auto& blk : source) {

        u64 val = blk.get<u64>(0) & mask;

        dest[dest_idx] |= (val << bit_offset);
        
        size_t new_offset = bit_offset + bit_width;

        if (new_offset > 64) {

            dest_idx++;
            u64 bits_in_prev = 64 - bit_offset;
            dest[dest_idx] |= (val >> bits_in_prev);
            
            bit_offset = new_offset - 64;
        } else if (new_offset == 64) {
            dest_idx++;
            bit_offset = 0;
        } else {
            bit_offset = new_offset;
        }
    }
    return dest;
}

void unpack_okvs(const std::vector<u64>& source, std::vector<block>& dest, u32 bit_width) {
    if (dest.empty()) return;

    if (bit_width == 64) {
        if (source.size() < dest.size()) {
            throw std::runtime_error("unpack_okvs: source is too small");
        }
        for (u64 i = 0; i < dest.size(); ++i) {
            dest[i] = block(0, source[i]);
        }
        return;
    }

    u64 src_idx = 0;
    u64 bit_offset = 0;
    u64 mask = (bit_width == 64) ? (u64)-1 : ((u64(1) << bit_width) - 1);

    for (u64 i = 0; i < dest.size(); ++i) {

        u64 val = (source[src_idx] >> bit_offset);

        u64 new_offset = bit_offset + bit_width;

        if (new_offset > 64) {

            src_idx++;
            u64 bits_from_prev = 64 - bit_offset;
            val |= (source[src_idx] << bits_from_prev);
            bit_offset = new_offset - 64;

        } else if (new_offset == 64) {

            src_idx++;
            bit_offset = 0;

        } else {

            bit_offset = new_offset;
        }

        dest[i] = block(0, val & mask);
    }
}
