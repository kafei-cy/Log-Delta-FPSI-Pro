#include "prefix_operation/prefix_operation_u64.h"

#include <algorithm>
#include <bitset>
#include <stdexcept>

using namespace oc;

namespace {

u32 prefix_full_size_for_window(u64 window)
{
  return static_cast<u32>(std::floor(std::log2(window + 1)) + 1);
}

u32 prefix_full_size(u32 delta)
{
  return prefix_full_size_for_window(2ULL * delta);
}

std::vector<u64> prefix_full_lengths_for_window(u64 window)
{
  const u32 size = prefix_full_size_for_window(window);
  std::vector<u64> lengths;
  lengths.reserve(size);
  for (u64 i = 0; i < size; ++i)
  {
    lengths.push_back(i);
  }
  return lengths;
}

std::vector<u64> prefix_full_lengths(u32 delta)
{
  return prefix_full_lengths_for_window(2ULL * delta);
}

std::vector<u64> prefix_sparse_lengths_for_window(u64 window)
{
  switch (window)
  {
  case 16:
    return {0, 2};
  case 32:
    return {0, 2};
  case 64:
    return {0, 3, 5};
  case 128:
    return {0, 3, 5};
  case 256:
    return {0, 3, 6};
  case 512:
    return {0, 3, 6};
  case 1024:
    return {0, 3, 6};
  case 2048:
    return {0, 4, 8};
  default:
    return prefix_full_lengths_for_window(window);
  }
}

std::vector<u64> prefix_sparse_lengths(u32 delta)
{
  return prefix_sparse_lengths_for_window(2ULL * delta);
}

std::vector<u64> prefix_sparse_lengths_lp_coordinate(u64 delta)
{
  // Lp apart uses width-delta coordinate intervals. These tables were chosen
  // by balancing receiver interval keys against the extra ECIPS rows.
  switch (delta)
  {
  case 16:
    return {0, 2};
  case 32:
    return {0, 3};
  case 64:
    return {0, 2, 4};
  case 128:
    return {0, 3, 5};
  case 256:
    return {0, 3, 6};
  default:
    return prefix_sparse_lengths_for_window(delta);
  }
}

u64 prefix_sparse_num_bound_for_window(u64 window)
{
  switch (window)
  {
  case 16:
    return 8;
  case 32:
    return 12;
  case 64:
    return 16;
  case 128:
    return 24;
  case 256:
    return 32;
  case 512:
    return 23;
  case 1024:
    return 31;
  case 2048:
    return 39;
  default:
    return static_cast<u64>(prefix_full_size_for_window(window)) * 2 + 50;
  }
}

bool contains_prefix_length(const std::vector<u64> &lengths, u64 prefix_length)
{
  return std::binary_search(lengths.begin(), lengths.end(), prefix_length);
}

u64 nearest_sparse_length(const std::vector<u64> &lengths, u64 prefix_length)
{
  auto it = std::lower_bound(lengths.begin(), lengths.end(), prefix_length);
  if (it == lengths.begin())
  {
    return *it;
  }
  --it;
  return *it;
}

std::vector<block> prefix_interval_aligned(u64 start, u64 end)
{
  if (start > end)
  {
    throw std::runtime_error("invalid sparse interval");
  }

  if (start == end)
  {
    return {block(start, 0)};
  }

  const u64 interval_len = end - start + 1;
  const u64 bit_width = static_cast<u64>(std::floor(std::log2(interval_len))) + 1;
  u64 aligned_start = start;
  const u64 align_mask = (1ULL << (bit_width - 1)) - 1;

  while (aligned_start <= end && (aligned_start & align_mask))
  {
    ++aligned_start;
  }

  if (aligned_start > end)
  {
    throw std::runtime_error("cannot align sparse interval");
  }

  const u64 right_len = end - aligned_start + 1;
  const u64 left_len = aligned_start - start;

  std::bitset<64> right_bits(right_len);
  std::bitset<64> left_bits(left_len);
  std::vector<block> results;
  u64 right_pos = aligned_start;
  u64 left_pos = aligned_start - 1;

  for (u64 i = bit_width; i >= 1; --i)
  {
    const u64 len = i - 1;
    if (right_bits[len])
    {
      results.push_back(block(right_pos >> len, len));
      right_pos += (1ULL << len);
    }

    if (left_bits[len])
    {
      results.push_back(block(left_pos >> len, len));
      left_pos -= (1ULL << len);
    }
  }

  return results;
}

} // namespace

u64 max_t_i(u64 x_l, u64 d){

  u64 max = 0;
  for (size_t i = d; i > 0; i--)
  {
    u64 mod_temp = 1ULL << i;
    if (x_l % mod_temp == 0)
    {
      max = i;
      break;
    }
  }
  return max;
}


void prefix_trie(u64 x_l, u64 x_r, std::vector<block> &prefixes){

  u64 d = std::floor(std::log2(x_r - x_l + 1));

  u64 d_2 = 1ULL << d;

  u64 start = x_l, end = x_r;

  if(((end - start + 1)%d_2 == 0)&& (start % d_2 == 0) ){
    block container = block(start >> d , d);
    prefixes.push_back(container);
    return;
  }else{
    u64 t = max_t_i(start, d);
    block container = block(start >> t , t);
    start = start + (1ULL << t);
    prefixes.push_back(container);
    prefix_trie(start, end, prefixes);
  }


}


void prefix_path(u64 w, u32 delta,std::vector<block> &prefixes_recv){

  u64 temp = std::floor(std::log2(2 * delta + 1)) + 1;

  u64 num_zeros = 0;

  u64 used_w(w);

  prefixes_recv.clear();

  block container;
  for (size_t i = 0; i < temp; ++i){

    num_zeros = i;
    container = block(((used_w >> num_zeros)), num_zeros);

    prefixes_recv.push_back(container);

  }

  return;
}

void prefix_path_plus(u64 w, u64 prefix_size, std::vector<block> &prefixes_recv){

  u64 temp = prefix_size;

  u64 num_zeros = 0;

  u64 used_w(w);

  prefixes_recv.clear();

  block container;
  for (size_t i = 0; i < temp; ++i){

    num_zeros = i;
    container = block(((used_w >> num_zeros)), num_zeros);

    prefixes_recv.push_back(container);

  }

  return;
}

void prefix_path_sparse(u64 w, u32 delta, std::vector<block> &prefixes_recv)
{
  auto lengths = prefix_sparse_lengths(delta);

  prefixes_recv.clear();
  prefixes_recv.reserve(lengths.size());

  for (u64 len : lengths)
  {
    prefixes_recv.push_back(block(w >> len, len));
  }
}

void prefix_path_sparse_lp_coordinate(u64 w, u32 delta, std::vector<block> &prefixes_recv)
{
  auto lengths = prefix_sparse_lengths_lp_coordinate(delta);

  prefixes_recv.clear();
  prefixes_recv.reserve(lengths.size());

  for (u64 len : lengths)
  {
    prefixes_recv.push_back(block(w >> len, len));
  }
}

void prefix_trie_sparse_for_window(u64 x_l, u64 x_r, u64 window, std::vector<block> &prefixes)
{
  std::vector<block> full_prefixes = prefix_interval_aligned(x_l, x_r);

  auto sparse_lengths = prefix_sparse_lengths_for_window(window);
  prefixes.clear();
  prefixes.reserve(prefix_sparse_num_bound_for_window(window));

  for (const block &prefix : full_prefixes)
  {
    const u64 len = prefix.mData[0];
    const u64 base = prefix.mData[1];

    if (contains_prefix_length(sparse_lengths, len))
    {
      prefixes.push_back(prefix);
      continue;
    }

    const u64 sparse_len = nearest_sparse_length(sparse_lengths, len);
    if (len < sparse_len)
    {
      throw std::runtime_error("sparse prefix length must not be larger than full prefix length");
    }

    const u64 shift = len - sparse_len;
    if (shift >= 63)
    {
      throw std::runtime_error("sparse prefix expansion is too large");
    }

    const u64 count = 1ULL << shift;
    const u64 expanded_base = base << shift;
    for (u64 i = 0; i < count; ++i)
    {
      prefixes.push_back(block(expanded_base + i, sparse_len));
    }
  }
}

void prefix_trie_sparse_lp_coordinate_impl(u64 x_l, u64 x_r, u32 delta, std::vector<block> &prefixes)
{
  std::vector<block> full_prefixes = prefix_interval_aligned(x_l, x_r);

  auto sparse_lengths = prefix_sparse_lengths_lp_coordinate(delta);
  prefixes.clear();
  prefixes.reserve(prefix_sparse_num_bound_for_window(delta));

  for (const block &prefix : full_prefixes)
  {
    const u64 len = prefix.mData[0];
    const u64 base = prefix.mData[1];

    if (contains_prefix_length(sparse_lengths, len))
    {
      prefixes.push_back(prefix);
      continue;
    }

    const u64 sparse_len = nearest_sparse_length(sparse_lengths, len);
    if (len < sparse_len)
    {
      throw std::runtime_error("sparse prefix length must not be larger than full prefix length");
    }

    const u64 shift = len - sparse_len;
    if (shift >= 63)
    {
      throw std::runtime_error("sparse prefix expansion is too large");
    }

    const u64 count = 1ULL << shift;
    const u64 expanded_base = base << shift;
    for (u64 i = 0; i < count; ++i)
    {
      prefixes.push_back(block(expanded_base + i, sparse_len));
    }
  }
}

void prefix_trie_sparse(u64 x_l, u64 x_r, u32 delta, std::vector<block> &prefixes)
{
  prefix_trie_sparse_for_window(x_l, x_r, 2ULL * delta, prefixes);
}

void prefix_trie_sparse_lp_coordinate(u64 x_l, u64 x_r, u32 delta, std::vector<block> &prefixes)
{
  prefix_trie_sparse_lp_coordinate_impl(x_l, x_r, delta, prefixes);
}

u32 prefix_sparse_size(u32 delta)
{
  return static_cast<u32>(prefix_sparse_lengths(delta).size());
}

u32 prefix_sparse_size_lp_coordinate(u32 delta)
{
  return static_cast<u32>(prefix_sparse_lengths_lp_coordinate(delta).size());
}

u64 prefix_sparse_num_bound(u32 delta)
{
  return prefix_sparse_num_bound_for_window(2ULL * delta);
}

u64 prefix_sparse_num_bound_lp_coordinate(u32 delta)
{
  return prefix_sparse_num_bound_for_window(delta);
}
