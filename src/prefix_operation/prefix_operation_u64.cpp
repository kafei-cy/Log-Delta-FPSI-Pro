#include "prefix_operation/prefix_operation_u64.h"

using namespace oc;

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





