#include "dIDG/dIDG_with_opprf_or_soprf.h"

using namespace oc;

u64 separate_empty_bin_tip = 0xFFFFFFFFFFFFFFFF;

std::vector<block> sender_dIDG_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index){

    assert(numElements_m * dimension  == input_set.size());
       
    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;

    std::vector<block> id_Q;
    dIDGSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }                              
    }  

    //for opprf
    std::vector<std::vector<block>> prepare_opprf_input;
    prepare_opprf_input.resize(numBins * dimension);
    // id_Q||k||prefix||alpha
    // insert into cuckoo hash table is id_Q
    u32 key_byte_size = sizeof(block) + sizeof(u64) + sizeof(block) + sizeof(u32);
    //number of all prefixes  
    u32 opprf_input_size = 0;

    std::vector<u64> Q_set(input_set);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];
        std::vector<block> prefixes;
        if ( index != separate_empty_bin_tip )
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];
            for (u64 k = 0; k < dimension; k++)
            {
                u64 Q_item = Q_set[index * dimension + k];

                prefix_path(Q_item, delta, prefixes);
                
                prepare_opprf_input[i * dimension + k].resize(prefixes.size());

                opprf_input_size += prefixes.size();

                std::vector<uint8_t> okvs_key_vec(key_byte_size);
                for (u32 p = 0; p < prefixes.size(); p++)
                {
                    memcpy(okvs_key_vec.data(), &real_id_Q, sizeof(block));
                    memcpy(okvs_key_vec.data() + sizeof(block), &k, sizeof(u64));
                    memcpy(okvs_key_vec.data() + sizeof(block) + sizeof(u64), &prefixes[p], sizeof(block));
                    memcpy(okvs_key_vec.data() + 2 * sizeof(block) + sizeof(u64), &alpha, sizeof(u32));

                    block hash_key = Hash::BytesToBlock(okvs_key_vec);

                    prepare_opprf_input[i* dimension + k][p] = hash_key;

                }

            }
        }
    }


    //numBins * dimension * prefixes_size
    //if empty, fill with BlockAllOne 
    //r_u_k_v for Sender
    u32 total_r_size = numBins * dimension * prefixes_size;
    std::vector<block> total_r(total_r_size);
    std::vector<block> opprf_input(opprf_input_size);
    std::vector<block> opprf_output(opprf_input_size);

    u32 count_opprf = 0;
    for (u32 i = 0; i < numBins * dimension; ++i)
    {
        u32 real_prefixes_size = prepare_opprf_input[i].size();

        u32 j;
        for(j = 0; j < real_prefixes_size; ++j)
        {
            opprf_input[count_opprf] = prepare_opprf_input[i][j];
            count_opprf += 1;
        }

        for (j = real_prefixes_size; j < prefixes_size; ++j)
        {
            total_r[i * prefixes_size + j] = block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF);
        }
        
    }

    opprfRecv(opprf_input, chl, opprf_output);

    u32 count_r = 0;
    for (u32 i = 0; i < total_r_size; ++i)
    {
        if (total_r[i] != block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF))
        {
            total_r[i] = opprf_output[count_r];
            count_r += 1;
        }else{
            total_r[i] = prng.get<block>();
        }
        
    }

    // check opprf_output
    assert(count_r == count_opprf);

    return total_r;



}

std::vector<block> receiver_dIDG_with_opprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.resize(numBins);

    std::vector<block> id_W;
    dIDGReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        std::set<u64> bin_index_set;

        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        simple_item_index[i].resize(size);
        for (u32 p = 0; p < size; ++p)
        {
            auto b = bin[p].idx(); 
            u64 w_index = b;
            simple_item_index[i][p] = w_index;
        }    	        
    } 

        //for opprf
    //get r_u_k for Receiver (as opprf's Sender)
    // opprf's value
    PRNG prng(sysRandomSeed());
    u32 total_r_size = numBins * dimension;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());


    // Worst Case
    // max_prefixes_size's worst case is around 2 * log2(delta)
    // We need leave enough space
    u64 max_prefixes_per_item = std::floor(std::log2(2 * delta + 1)) * 2 + 50; 
    
    u64 max_possible_size = (u64)id_W.size() * dimension * max_prefixes_per_item;

    std::vector<block> opprf_keys(max_possible_size);
    std::vector<block> opprf_values(max_possible_size);

    // Key = id_W || k || prefix || alpha
    u32 key_byte_size = sizeof(block) + sizeof(u64) + sizeof(block) + sizeof(u32);
    //number of all prefixes  
    u64 opprf_real_key_size = 0;
 
    std::vector<u64> W_set(input_set);
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];

            for (u64 k = 0; k < dimension; k++)
            {
                u64 index = simple_item_index[i][p];
                u64 w_item = W_set[index * dimension + k];
                
                u64 start = (w_item > delta) ? (w_item - delta) : 0; 
                u64 end = w_item + delta;

                std::vector<block> current_prefixes;
                prefix_trie(start, end, current_prefixes);

                u32 prefix_size = current_prefixes.size();
                block r_val = total_r[i * dimension + k];

                for (u32 t = 0; t < prefix_size; ++t)
                {
                    // for debug
                    if (opprf_real_key_size >= max_possible_size) {
                         throw std::runtime_error("OPPRF input buffer overflow! Increase estimation.");
                    }
                    std::vector<uint8_t> okvs_key_vec(key_byte_size);

                    // Key = id_W || k || prefix || alpha
                    memcpy(okvs_key_vec.data(), &id_val, sizeof(block));
                    memcpy(okvs_key_vec.data() + sizeof(block), &k, sizeof(u64));
                    memcpy(okvs_key_vec.data() + sizeof(block) + sizeof(u64), &current_prefixes[t], sizeof(block)); 
                    memcpy(okvs_key_vec.data() + 2 * sizeof(block) + sizeof(u64), &alpha, sizeof(u32));

                    block final_key = Hash::BytesToBlock(okvs_key_vec);

                    opprf_keys[opprf_real_key_size]   = final_key;
                    opprf_values[opprf_real_key_size] = r_val;

                    opprf_real_key_size++;
                }
            }

        }
        
    }
    opprf_keys.resize(opprf_real_key_size);
    opprf_values.resize(opprf_real_key_size);

    std::map<block, block> dedup_map;

    for(size_t i = 0; i < opprf_real_key_size; ++i) {
        dedup_map[opprf_keys[i]] = opprf_values[i];
    }

    opprf_keys.clear();
    opprf_values.clear();
    
    opprf_keys.reserve(dedup_map.size());
    opprf_values.reserve(dedup_map.size());

    for(const auto& pair : dedup_map) {
        opprf_keys.push_back(pair.first);
        opprf_values.push_back(pair.second);
    }

    opprf_real_key_size = opprf_keys.size();

    opprfSend(opprf_keys, opprf_values, chl);


    return total_r;

}




std::vector<block> sender_dIDG_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index){

    assert(numElements_m * dimension  == input_set.size());
       
    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;

    std::vector<block> id_Q;
    dIDGSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }                              
    }  

    //for soprf
    //actually for okvs key, prepare_soprf_input is just okvs's receiver's input
    std::vector<std::vector<block>> prepare_soprf_input;
    prepare_soprf_input.resize(numBins * dimension);
    // id_Q||k||prefix||alpha
    // insert into cuckoo hash table is id_Q
    u32 key_byte_size = sizeof(block) + sizeof(u64) + sizeof(block) + sizeof(u32);
    //number of all prefixes  
    u32 soprf_input_size = 0;

    //for soprf
    block sk_receiver;
    coproto::sync_wait(chl.recv(sk_receiver));

    oc::AES ske_receiver;
    ske_receiver.setKey(sk_receiver);

    std::vector<std::vector<block>> soprf_sum;
    soprf_sum.resize(numBins * dimension);

    std::vector<u64> Q_set(input_set);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];
        std::vector<block> prefixes;
        if ( index != separate_empty_bin_tip )
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];
            for (u64 k = 0; k < dimension; k++)
            {
                u64 Q_item = Q_set[index * dimension + k];

                prefix_path(Q_item, delta, prefixes);
                
                prepare_soprf_input[i * dimension + k].resize(prefixes.size());

                soprf_sum[i * dimension + k].resize(prefixes_size);

                soprf_input_size += prefixes.size();

                std::vector<uint8_t> okvs_key_vec(key_byte_size);
                for (u32 p = 0; p < prefixes.size(); p++)
                {
                    memcpy(okvs_key_vec.data(), &real_id_Q, sizeof(block));
                    memcpy(okvs_key_vec.data() + sizeof(block), &k, sizeof(u64));
                    memcpy(okvs_key_vec.data() + sizeof(block) + sizeof(u64), &prefixes[p], sizeof(block));
                    memcpy(okvs_key_vec.data() + 2 * sizeof(block) + sizeof(u64), &alpha, sizeof(u32));

                    block hash_key = Hash::BytesToBlock(okvs_key_vec);

                    prepare_soprf_input[i* dimension + k][p] = hash_key;

                    soprf_sum[i * dimension + k][p] = ske_receiver.ecbEncBlock(hash_key);
                }

            }
        }
    }

    //get f_0_jkv, use soprf, sender as soprf's receiver
    std::vector<block> sender_soprf_output(numBins * dimension * prefixes_size);
    std::vector<block> receiver_soprf_output(numBins * dimension * prefixes_size);
    

    for (u32 i = 0; i < numBins * dimension; ++i)
    {
        u32 real_prefixes_size = prepare_soprf_input[i].size();

        for(u32 j = 0; j < prefixes_size; ++j)
        {
            u64 index = i * prefixes_size + j;
            if (real_prefixes_size == prefixes_size)
            {
                sender_soprf_output[index] = prng.get<block>();
                receiver_soprf_output[index] = soprf_sum[i][j] - sender_soprf_output[index];
            }else{
                sender_soprf_output[index] = prng.get<block>();
                receiver_soprf_output[index] = prng.get<block>();
            }
        }
        
    }
    coproto::sync_wait(chl.send(receiver_soprf_output));


    //get sender okvs input (sender as okvs's receiver)
    u32 total_r_size = numBins * dimension * prefixes_size;
    std::vector<block> okvs_input(soprf_input_size);
    std::vector<block> okvs_output(soprf_input_size);
    std::vector<block> total_r(total_r_size);

    u32 count_okvs = 0;
    for (u32 i = 0; i < numBins * dimension; ++i)
    {
        u32 real_prefixes_size = prepare_soprf_input[i].size();

        u32 j;
        for(j = 0; j < real_prefixes_size; ++j)
        {
            okvs_input[count_okvs] = prepare_soprf_input[i][j];
            count_okvs += 1;
        }

        for (j = real_prefixes_size; j < prefixes_size; ++j)
        {
            total_r[i * prefixes_size + j] = block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF);
        }
        
    }

    //start OKVS
    //as okvs recviver
    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size = mPaxos_d.size();
    
    std::vector<block> okvs_R(okvs_size);
    // coproto::sync_wait(chl.recv(okvs_R));

    //new change, use packed okvs, reduce comm of okvs
    std::vector<uint64_t> packed_data(okvs_size);
    coproto::sync_wait(chl.recv(packed_data));

    u64 bit_width = 64;
    unpack_okvs(packed_data, okvs_R, bit_width);


    
    mPaxos_d.decode<block>(okvs_input, okvs_output, okvs_R, 1);

    u32 count_r = 0;
    for (u64 i = 0; i < total_r_size; i++)
    {
        if (total_r[i] != block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF))
        {
            // total_r[i] = okvs_output[count_r] - sender_soprf_output[i];
            block temp = block(0, okvs_output[count_r].mData[0]);
            block sender_temp = block(0, sender_soprf_output[i].mData[0]);
            total_r[i] = temp - sender_temp;
            count_r++;
        }else{
            total_r[i] = prng.get<block>();
        }
        
    }
    
    // check okvs_output
    assert(count_r == count_okvs);


    //return okvs decode value - f_0_j,k,v
    return total_r;
}

std::vector<block> receiver_dIDG_with_soprf(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.resize(numBins);

    std::vector<block> id_W;
    dIDGReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        std::set<u64> bin_index_set;

        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        simple_item_index[i].resize(size);
        for (u32 p = 0; p < size; ++p)
        {
            auto b = bin[p].idx(); 
            u64 w_index = b;
            simple_item_index[i][p] = w_index;
        }    	        
    }   

    //for soprf
    PRNG prng(sysRandomSeed());
    oc::AES ske_receiver;
    block sk_receiver = prng.get<block>();
    ske_receiver.setKey(sk_receiver);

    coproto::sync_wait(chl.send(sk_receiver));



    // Worst Case
    // max_prefixes_size's worst case is around 2 * log2(delta)
    // We need leave enough space
    u64 max_prefixes_per_item = std::floor(std::log2(2 * delta + 1)) * 2 + 50; 
    
    u64 max_possible_size = (u64)id_W.size() * dimension * max_prefixes_per_item;


    //for protocol phase 5
    //prepare OKVS key and value
    std::vector<block> soprf_keys(max_possible_size);
    std::vector<block> soprf_values(max_possible_size);

    // Key = id_W || k || prefix || alpha
    u32 key_byte_size = sizeof(block) + sizeof(u64) + sizeof(block) + sizeof(u32);
    //number of all prefixes  
    u64 soprf_real_key_size = 0;
 
    std::vector<u64> W_set(input_set);
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];

            for (u64 k = 0; k < dimension; k++)
            {
                u64 index = simple_item_index[i][p];
                u64 w_item = W_set[index * dimension + k];
                
                u64 start = (w_item > delta) ? (w_item - delta) : 0; 
                u64 end = w_item + delta;

                std::vector<block> current_prefixes;
                prefix_trie(start, end, current_prefixes);

                u32 prefix_size = current_prefixes.size();

                for (u32 t = 0; t < prefix_size; ++t)
                {
                    // for debug
                    if (soprf_real_key_size >= max_possible_size) {
                         throw std::runtime_error("OPPRF input buffer overflow! Increase estimation.");
                    }
                    std::vector<uint8_t> okvs_key_vec(key_byte_size);

                    // Key = Neighbor || k || prefix || alpha
                    memcpy(okvs_key_vec.data(), &id_val, sizeof(block));
                    memcpy(okvs_key_vec.data() + sizeof(block), &k, sizeof(u64));
                    memcpy(okvs_key_vec.data() + sizeof(block) + sizeof(u64), &current_prefixes[t], sizeof(block)); 
                    memcpy(okvs_key_vec.data() + 2 * sizeof(block) + sizeof(u64), &alpha, sizeof(u32));

                    block final_key = Hash::BytesToBlock(okvs_key_vec);

                    soprf_keys[soprf_real_key_size]   = final_key;
                    soprf_values[soprf_real_key_size] = ske_receiver.ecbEncBlock(final_key);

                    soprf_real_key_size++;
                }
            }

        }
        
    }
    soprf_keys.resize(soprf_real_key_size);
    soprf_values.resize(soprf_real_key_size);


    //reduce duplicate keys
    std::map<block, block> dedup_map;

    for(size_t i = 0; i < soprf_real_key_size; ++i) {
        dedup_map[soprf_keys[i]] = soprf_values[i];
    }

    soprf_keys.clear();
    soprf_values.clear();
    
    soprf_keys.reserve(dedup_map.size());
    soprf_values.reserve(dedup_map.size());

    for(const auto& pair : dedup_map) {
        soprf_keys.push_back(pair.first);
        soprf_values.push_back(pair.second);
    }

    soprf_real_key_size = soprf_keys.size();

    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
    std::vector<block> receiver_soprf_output(numBins * dimension * prefixes_size);
    //get f_1_j,k,v
    coproto::sync_wait(chl.recv(receiver_soprf_output));

    for (u64 i = 0; i < receiver_soprf_output.size(); i++)
    {
        block temp = block(0, receiver_soprf_output[i].mData[0]); 
        receiver_soprf_output[i] = temp;
    }
    


    //start OKVS
    //as OKVS sender
    u64 receiver_key_size = soprf_real_key_size;
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size = mPaxos_e.size();
    std::vector<block> okvs_R(okvs_size);
    mPaxos_e.solve<block>(soprf_keys, soprf_values, okvs_R, nullptr, 1);

    coproto::sync_wait(chl.send(receiver_key_size));

    // coproto::sync_wait(chl.send(okvs_R));
    u64 bit_width = 64;
    std::vector<u64> packed_data = pack_okvs(okvs_R, bit_width);
    coproto::sync_wait(chl.send(packed_data));



    //return f_1_j,k,v
    return receiver_soprf_output;



}


std::vector<block> sender_dIDG_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index){

    assert(numElements_m * dimension  == input_set.size());
       
    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = std::floor(std::log2(delta + 1)) + 1;

    std::vector<block> id_Q;
    dIDGSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }                              
    }  

    //for opprf
    std::vector<std::vector<block>> prepare_opprf_input;
    prepare_opprf_input.resize(numBins * 2 * dimension);
    // ID_Q||sigma||k||prefix||alpha||p_norm
    u32 key_byte_size = sizeof(block) + sizeof(u32) + sizeof(u64) + sizeof(block) + sizeof(u32) + sizeof(u32);
    //number of all prefixes  
    u32 opprf_input_size = 0;

    std::vector<u64> Q_set(input_set);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];

        if (index != separate_empty_bin_tip)
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];

            for (u32 sigma = 0; sigma < 2; sigma++)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    u64 Q_item = Q_set[index * dimension + k];
                    std::vector<block> prefixes;

                    //use half_delta, We need to prevent the loss of precision
                    u64 temp_prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;
                    prefix_path_plus(Q_item, temp_prefixes_size, prefixes);
                    
                    u32 current_p_size = prefixes.size();

                    u64 vec_idx = i * (2 * dimension) + sigma * dimension + k;
                    
                    u32 num_components = p_norm + 1;
                    prepare_opprf_input[vec_idx].resize(current_p_size * num_components);
                    opprf_input_size += (current_p_size * num_components);

                    std::vector<uint8_t> okvs_key_vec(key_byte_size);

                    for (u32 p = 0; p < current_p_size; p++)
                    {
                        //p = 1 to p+1
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            size_t offset = 0;
                            memcpy(okvs_key_vec.data() + offset, &real_id_Q, sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &sigma, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &k, sizeof(u64));
                            offset += sizeof(u64);

                            memcpy(okvs_key_vec.data() + offset, &prefixes[p], sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &alpha, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &h, sizeof(u32));

                            block hash_key = Hash::BytesToBlock(okvs_key_vec);

                            u32 flat_idx = p * num_components + (h - 1);
                            prepare_opprf_input[vec_idx][flat_idx] = hash_key;
                        }
                    }
                }
            }
        }
    }
    //numBins * sigma_size * dimension * prefixes_size * p_norm
    //if empty, fill with BlockAllOne 
    //r_u_k_v for Sender
    u32 num_components = p_norm + 1;
    u32 total_r_size = numBins * 2 * dimension * prefixes_size * num_components;
    std::vector<block> total_r(total_r_size);
    std::vector<block> opprf_input(opprf_input_size);
    std::vector<block> opprf_output(opprf_input_size);

    u32 count_opprf = 0;
    for (u32 i = 0; i < numBins * 2 * dimension; ++i)
    {
        u32 real_element_count = prepare_opprf_input[i].size();

        u32 j;
        for(j = 0; j < real_element_count; ++j)
        {
            opprf_input[count_opprf] = prepare_opprf_input[i][j];
            count_opprf += 1;
        }

        u32 max_dim_size = prefixes_size * num_components;
        for (j = real_element_count; j < max_dim_size; ++j)
        {
            total_r[i * max_dim_size + j] = block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF);
        }
        
    }

    opprfRecv(opprf_input, chl, opprf_output);

    u32 count_r = 0;
    for (u32 i = 0; i < total_r_size; ++i)
    {
        if (total_r[i] != block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF))
        {
            total_r[i] = opprf_output[count_r];
            count_r += 1;
        }else{
            total_r[i] = prng.get<block>();
        }
        
    }

    // check opprf_output
    assert(count_r == count_opprf);

    return total_r;




}

std::vector<block> receiver_dIDG_with_opprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.resize(numBins);

    std::vector<block> id_W;
    dIDGReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        std::set<u64> bin_index_set;

        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        simple_item_index[i].resize(size);
        for (u32 p = 0; p < size; ++p)
        {
            auto b = bin[p].idx(); 
            u64 w_index = b;
            simple_item_index[i][p] = w_index;
        }    	        
    } 

    // for opprf
    // get r_u_k_p for Receiver (as opprf's Sender)
    // opprf's value = random part + compute part
    // get opprf's random value part
    PRNG prng(sysRandomSeed());
    u32 num_components = p_norm + 1; 
    u32 total_r_size = numBins * dimension * num_components;
    std::vector<block> total_r(total_r_size);
    prng.get(total_r.data(), total_r.size());


    // Worst Case
    // max_prefixes_size's worst case is around 2 * log2(delta)
    // We need leave enough space
    // sender's prefix_path input is delta/2
    u64 max_prefixes_per_item = std::floor(std::log2(2 * delta / 2 + 1)) * 2 + 50; 

    u64 max_possible_size = (u64)id_W.size() * dimension * max_prefixes_per_item * 2 * num_components;

    std::vector<block> opprf_keys(max_possible_size);
    std::vector<block> opprf_values(max_possible_size);

    // Key = id_W|| sigma || k || prefix || alpha || p_norm
    u32 key_byte_size = sizeof(block) + sizeof(u32) + sizeof(u64) + sizeof(block) + sizeof(u32) + sizeof(u32);
    // number of all prefixes  
    u64 opprf_real_key_size = 0;
 
    std::vector<u64> W_set(input_set);
    // --- Main Loop ---
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];

            for (u32 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    u64 index = simple_item_index[i][p];
                    u64 w_item = W_set[index * dimension + k];
                    
                    std::vector<block> current_prefixes;
                    
                    if (sigma == 0) {
                        // Sigma 0: Range [w - delta, w]
                        u64 start_w0 = (w_item > delta) ? (w_item - delta) : 0; 
                        u64 end_w0 = w_item;
                        prefix_trie(start_w0, end_w0, current_prefixes);
                    } 
                    else { // sigma == 1
                        // Sigma 1: Range [w + 1, w + delta]
                        u64 start_w1 = w_item + 1; 
                        u64 end_w1 = w_item + delta;
                        prefix_trie(start_w1, end_w1, current_prefixes);
                    }

                    u32 prefix_size = current_prefixes.size();

                    u64 r_base_idx = i * dimension * num_components + k * num_components;
                    for (u32 t = 0; t < prefix_size; ++t)
                    {
                        block prefix_blk = current_prefixes[t];
                        
                        u64 shift = prefix_blk.mData[0];
                        u64 base_val = prefix_blk.mData[1] << shift;
                        u64 bound_val = 0;

                        if (sigma == 0) {
                            // Bound(0, x): Upper Bound
                            u64 mask = (shift >= 64) ? 0xFFFFFFFFFFFFFFFF : ((1ULL << shift) - 1);
                            bound_val = base_val | mask;
                        } else {
                            // Bound(1, x): Lower Bound
                            bound_val = base_val;
                        }

                        // |w - Bound|
                        u64 dist = (w_item > bound_val) ? (w_item - bound_val) : (bound_val - w_item);

                        // Components h (1..p+1)
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            block r_rnd = total_r[r_base_idx + (h - 1)];
                            block final_val;

                            // get opprf Value
                            if (h <= p_norm) {
                                // Value = r + |w - Bound|^h
                                u64 dist_pow = 1;
                                for(u32 exp = 0; exp < h; ++exp) dist_pow *= dist;
                                final_val = r_rnd + block(0, dist_pow);
                            } else {
                                // Value = r 
                                final_val = r_rnd;
                            }

                            // Key = id_W || sigma || k || prefix || alpha || h
                            std::vector<uint8_t> okvs_key_vec(key_byte_size);
                            size_t offset = 0;
                            memcpy(okvs_key_vec.data() + offset, &id_val, sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &sigma, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &k, sizeof(u64));
                            offset += sizeof(u64);

                            memcpy(okvs_key_vec.data() + offset, &prefix_blk, sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &alpha, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &h, sizeof(u32));            

                            block final_key = Hash::BytesToBlock(okvs_key_vec);

                            opprf_keys[opprf_real_key_size] = final_key;
                            opprf_values[opprf_real_key_size] = final_val;

                            opprf_real_key_size++;
                        }
                    }
                }
            }
        }
    }
    opprf_keys.resize(opprf_real_key_size);
    opprf_values.resize(opprf_real_key_size);

    // std::cout << "Original Key Count: " << opprf_real_key_size << std::endl;

    std::map<block, block> dedup_map;
    for(size_t i = 0; i < opprf_real_key_size; ++i) {
        if (dedup_map.find(opprf_keys[i]) != dedup_map.end()) {
            if (dedup_map[opprf_keys[i]] != opprf_values[i]) {
                std::cout << "CRITICAL WARNING: Key Collision with DIFFERENT Values!" << std::endl;
            }
        }
        dedup_map[opprf_keys[i]] = opprf_values[i];
    }

    opprf_keys.clear();
    opprf_values.clear();
    
    opprf_keys.reserve(dedup_map.size());
    opprf_values.reserve(dedup_map.size());

    for(const auto& pair : dedup_map) {
        opprf_keys.push_back(pair.first);
        opprf_values.push_back(pair.second);
    }

    opprf_real_key_size = opprf_keys.size();

    opprfSend(opprf_keys, opprf_values, chl);


    return total_r;

}


std::vector<block> sender_dIDG_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<u64> &cuckoo_item_index){
    
    assert(numElements_m * dimension  == input_set.size());
       
    //for dIDG
    PRNG prng(sysRandomSeed());
    oc::CuckooIndex cuckoo;
    cuckoo.init(numElements_m, ssp, 0, 3);
    std::vector<block> ceil_block_set;
    u32 prefixes_size = std::floor(std::log2(delta + 1)) + 1;

    std::vector<block> id_Q;
    dIDGSender(numElements_m, numElements_n, delta, dimension, chl, input_set, id_Q);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    cuckoo.insert(id_Q, cuckooSeed);

    u32 numBins = cuckoo.mNumBins;

    cuckoo_item_index.resize(numBins);

    for (u32 i = 0; i < numBins; ++i)
    {
        auto bin = cuckoo.mBins[i];
        if (bin.isEmpty() == false)
        {
            auto b = bin.idx();
            cuckoo_item_index[i] = b;

        }else{
            cuckoo_item_index[i] = separate_empty_bin_tip;
        }                              
    }  

    //for soprf
    std::vector<std::vector<block>> prepare_soprf_input;
    prepare_soprf_input.resize(numBins * 2 * dimension);
    // id_Q||sigma||k||prefix||alpha||p_norm
    u32 key_byte_size = sizeof(block) + sizeof(u32) + sizeof(u64) + sizeof(block) + sizeof(u32) + sizeof(u32);
    //number of all prefixes  
    u32 soprf_input_size = 0;

    //for soprf
    block sk_receiver;
    coproto::sync_wait(chl.recv(sk_receiver));

    oc::AES ske_receiver;
    ske_receiver.setKey(sk_receiver);

    std::vector<std::vector<block>> soprf_sum;
    soprf_sum.resize(numBins * 2 * dimension);

    std::vector<u64> Q_set(input_set);
    for (u32 i = 0; i < numBins; i++)
    {
        auto bin = cuckoo.mBins[i];
        u64 index = cuckoo_item_index[i];

        if (index != separate_empty_bin_tip)
        {
            auto alpha = bin.hashIdx();
            block real_id_Q = id_Q[index];

            for (u32 sigma = 0; sigma < 2; sigma++)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    u64 Q_item = Q_set[index * dimension + k];
                    std::vector<block> prefixes;

                    //use half_delta, We need to prevent the loss of precision
                    u64 temp_prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;
                    prefix_path_plus(Q_item, temp_prefixes_size, prefixes);
                    
                    u32 current_p_size = prefixes.size();

                    u64 vec_idx = i * (2 * dimension) + sigma * dimension + k;
                    
                    u32 num_components = p_norm + 1;

                    prepare_soprf_input[vec_idx].resize(current_p_size * num_components);

                    soprf_sum[vec_idx].resize(current_p_size * num_components);

                    soprf_input_size += (current_p_size * num_components);

                    std::vector<uint8_t> okvs_key_vec(key_byte_size);

                    for (u32 p = 0; p < current_p_size; p++)
                    {
                        //p = 1 to p+1
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            size_t offset = 0;
                            memcpy(okvs_key_vec.data() + offset, &real_id_Q, sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &sigma, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &k, sizeof(u64));
                            offset += sizeof(u64);

                            memcpy(okvs_key_vec.data() + offset, &prefixes[p], sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &alpha, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &h, sizeof(u32));

                            block hash_key = Hash::BytesToBlock(okvs_key_vec);

                            u32 flat_idx = p * num_components + (h - 1);
                            
                            prepare_soprf_input[vec_idx][flat_idx] = hash_key;

                            soprf_sum[vec_idx][flat_idx] = ske_receiver.ecbEncBlock(hash_key);
                        }
                    }
                }
            }
        }
    }

    //as soprf's receiver
    //get f_0_j_alpha_k_v_h, h \in {1, 2 ... p_norm + 1}
    u32 num_components = p_norm + 1;
    std::vector<block> sender_soprf_output(numBins * 2 * dimension * prefixes_size * num_components);
    std::vector<block> receiver_soprf_output(numBins * 2 * dimension * prefixes_size * num_components);

    for (u64 i = 0; i < numBins * 2 * dimension; i++)
    {
        u32 real_size = prepare_soprf_input[i].size();

        for (u64 j = 0; j < prefixes_size * num_components; j++)
        {
            u64 index = i * prefixes_size * num_components + j;
            if (real_size == prefixes_size * num_components)
            {
                sender_soprf_output[index] = prng.get<block>();
                receiver_soprf_output[index] = soprf_sum[i][j] - sender_soprf_output[index];
            }else{
                sender_soprf_output[index] = prng.get<block>();
                receiver_soprf_output[index] = prng.get<block>();
            }
        }
        
    }
    coproto::sync_wait(chl.send(receiver_soprf_output));


    //get sender okvs input (sender as okvs's receiver)
    u32 total_r_size = numBins * 2 * dimension * prefixes_size * num_components;
    std::vector<block> okvs_input(soprf_input_size);
    std::vector<block> okvs_output(soprf_input_size);
    std::vector<block> total_r(total_r_size);

    u32 count_okvs = 0;
    for (u32 i = 0; i < numBins * 2 * dimension; ++i)
    {
        u32 real_size = prepare_soprf_input[i].size();

        u32 j;
        for(j = 0; j < real_size; ++j)
        {
            okvs_input[count_okvs] = prepare_soprf_input[i][j];
            count_okvs += 1;
        }

        for (j = real_size; j < prefixes_size * num_components; ++j)
        {
            total_r[i * prefixes_size * num_components + j] = block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF);
        }
        
    }

    //start OKVS
    //as okvs recviver
    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size = mPaxos_d.size();
    
    std::vector<block> okvs_R(okvs_size);
    // coproto::sync_wait(chl.recv(okvs_R));

    std::vector<u64> packed_data(okvs_size);
    coproto::sync_wait(chl.recv(packed_data));

    u64 bit_width = 64;
    unpack_okvs(packed_data, okvs_R, bit_width);

    
    mPaxos_d.decode<block>(okvs_input, okvs_output, okvs_R, 1);

    u32 count_r = 0;
    for (u64 i = 0; i < total_r_size; i++)
    {
        if (total_r[i] != block(0xFFFFFFFFFFFFFFFF,0xFFFFFFFFFFFFFFFF))
        {
            // total_r[i] = okvs_output[count_r] - sender_soprf_output[i];
            block temp = block(0, okvs_output[count_r].mData[0]);
            block sender_temp = block(0, sender_soprf_output[i].mData[0]);
            total_r[i] = temp - sender_temp;
            count_r++;
        }else{
            total_r[i] = prng.get<block>();
        }
        
    }
    
    // check okvs_output
    assert(count_r == count_okvs);



    return total_r;
}

std::vector<block> receiver_dIDG_with_soprf_lp(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, std::vector<std::vector<u64>> &simple_item_index, u64 &receiver_soprf_num){

    assert(numElements_n * dimension  == input_set.size());
    //get numBins
    oc::CuckooParam params = oc::CuckooIndex<>::selectParams(numElements_m, ssp, 0, 3);
    u32 numBins = params.numBins();

    simple_item_index.resize(numBins);

    std::vector<block> id_W;
    dIDGReceiver(numElements_m, numElements_n, delta, dimension, chl, input_set, id_W, receiver_soprf_num);

    block cuckooSeed = block(0x235677879795a931, 0x784915879d3e658a);
    volePSI::SimpleIndex sIdx;
    sIdx.init(numBins, id_W.size(), ssp, 3);
    sIdx.insertItems(id_W, cuckooSeed);

    for (u32 i = 0; i < numBins; ++i)
    {
        std::set<u64> bin_index_set;

        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        simple_item_index[i].resize(size);
        for (u32 p = 0; p < size; ++p)
        {
            auto b = bin[p].idx(); 
            u64 w_index = b;
            simple_item_index[i][p] = w_index;
        }    	        
    } 

    //for soprf
    PRNG prng(sysRandomSeed());
    oc::AES ske_receiver;
    block sk_receiver = prng.get<block>();
    ske_receiver.setKey(sk_receiver);

    coproto::sync_wait(chl.send(sk_receiver));

    // Worst Case
    // max_prefixes_size's worst case is around 2 * log2(delta)
    // We need leave enough space
    // sender's prefix_path input is delta/2
    u64 num_components = p_norm + 1;
    u64 max_prefixes_per_item = std::floor(std::log2(2 * delta / 2 + 1)) * 2 + 50; 

    u64 max_possible_size = (u64)id_W.size() * dimension * max_prefixes_per_item * 2 * num_components;

    std::vector<block> soprf_keys(max_possible_size);
    std::vector<block> soprf_values(max_possible_size);

    // Key = Neighbor|| sigma || k || prefix || alpha || p_norm
    u32 key_byte_size = sizeof(block) + sizeof(u32) + sizeof(u64) + sizeof(block) + sizeof(u32) + sizeof(u32);
    // number of all prefixes  
    u64 soprf_real_key_size = 0;
 
    std::vector<u64> W_set(input_set);
    // --- Main Loop ---
    for (u64 i = 0; i < numBins; ++i)
    {
        auto bin = sIdx.mBins[i];
        auto size = sIdx.mBinSizes[i];

        for (u32 p = 0; p < size; p++)
        {
            auto id_W_index = bin[p].idx();
            auto alpha = bin[p].hashIdx();
            block id_val = id_W[id_W_index];

            for (u32 sigma = 0; sigma < 2; ++sigma)
            {
                for (u64 k = 0; k < dimension; k++)
                {
                    u64 index = simple_item_index[i][p];
                    u64 w_item = W_set[index * dimension + k];
                    
                    std::vector<block> current_prefixes;
                    
                    if (sigma == 0) {
                        // Sigma 0: Range [w - delta, w]
                        u64 start_w0 = (w_item > delta) ? (w_item - delta) : 0; 
                        u64 end_w0 = w_item;
                        prefix_trie(start_w0, end_w0, current_prefixes);
                    } 
                    else { // sigma == 1
                        // Sigma 1: Range [w + 1, w + delta]
                        u64 start_w1 = w_item + 1; 
                        u64 end_w1 = w_item + delta;
                        prefix_trie(start_w1, end_w1, current_prefixes);
                    }

                    u32 prefix_size = current_prefixes.size();

                    // u64 r_base_idx = i * dimension * num_components + k * num_components;
                    for (u32 t = 0; t < prefix_size; ++t)
                    {
                        block prefix_blk = current_prefixes[t];
                        
                        u64 shift = prefix_blk.mData[0];
                        u64 base_val = prefix_blk.mData[1] << shift;
                        u64 bound_val = 0;

                        if (sigma == 0) {
                            // Bound(0, x): Upper Bound
                            u64 mask = (shift >= 64) ? 0xFFFFFFFFFFFFFFFF : ((1ULL << shift) - 1);
                            bound_val = base_val | mask;
                        } else {
                            // Bound(1, x): Lower Bound
                            bound_val = base_val;
                        }

                        // |w - Bound|
                        u64 dist = (w_item > bound_val) ? (w_item - bound_val) : (bound_val - w_item);

                        // Components h (1..p+1)
                        for (u32 h = 1; h <= num_components; ++h)
                        {
                            block final_val;

                            // get soprf Value
                            if (h <= p_norm) {
                                // Value =  |w - Bound|^h
                                u64 dist_pow = 1;
                                for(u32 exp = 0; exp < h; ++exp) dist_pow *= dist;
                                final_val = block(0, dist_pow);
                            } else {
                                // Value = 0
                                final_val = block(0, 0);
                            }

                            // Key = Neighbor || sigma || k || prefix || alpha || h
                            std::vector<uint8_t> okvs_key_vec(key_byte_size);
                            size_t offset = 0;
                            memcpy(okvs_key_vec.data() + offset, &id_val, sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &sigma, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &k, sizeof(u64));
                            offset += sizeof(u64);

                            memcpy(okvs_key_vec.data() + offset, &prefix_blk, sizeof(block));
                            offset += sizeof(block);

                            memcpy(okvs_key_vec.data() + offset, &alpha, sizeof(u32));
                            offset += sizeof(u32);

                            memcpy(okvs_key_vec.data() + offset, &h, sizeof(u32));            

                            block final_key = Hash::BytesToBlock(okvs_key_vec);

                            soprf_keys[soprf_real_key_size] = final_key;
                            soprf_values[soprf_real_key_size] = final_val + ske_receiver.ecbEncBlock(final_key) ;

                            soprf_real_key_size++;
                        }
                    }
                }
            }
        }
    }
    soprf_keys.resize(soprf_real_key_size);
    soprf_values.resize(soprf_real_key_size);


    std::map<block, block> dedup_map;
    for(size_t i = 0; i < soprf_real_key_size; ++i) {
        if (dedup_map.find(soprf_keys[i]) != dedup_map.end()) {
            if (dedup_map[soprf_keys[i]] != soprf_values[i]) {
                std::cout << "CRITICAL WARNING: Key Collision with DIFFERENT Values!" << std::endl;
            }
        }
        dedup_map[soprf_keys[i]] = soprf_values[i];
    }


    soprf_keys.clear();
    soprf_values.clear();
    
    soprf_keys.reserve(dedup_map.size());
    soprf_values.reserve(dedup_map.size());

    for(const auto& pair : dedup_map) {
        soprf_keys.push_back(pair.first);
        soprf_values.push_back(pair.second);
    }

    soprf_real_key_size = soprf_keys.size();


    u32 prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;
    std::vector<block> receiver_soprf_output(numBins * 2 * dimension * prefixes_size * num_components);
    //get f_1_j,sigam,k,v,h
    coproto::sync_wait(chl.recv(receiver_soprf_output));

    for (u64 i = 0; i < receiver_soprf_output.size(); i++)
    {
        block temp = block(0, receiver_soprf_output[i].mData[0]); 
        receiver_soprf_output[i] = temp;
    }

    //start OKVS
    //as OKVS sender
    u64 receiver_key_size = soprf_real_key_size;
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size = mPaxos_e.size();
    std::vector<block> okvs_R(okvs_size);
    mPaxos_e.solve<block>(soprf_keys, soprf_values, okvs_R, nullptr, 1);

    coproto::sync_wait(chl.send(receiver_key_size));
    // coproto::sync_wait(chl.send(okvs_R));
    u64 bit_width = 64;
    std::vector<u64> packed_data = pack_okvs(okvs_R, bit_width);
    coproto::sync_wait(chl.send(packed_data));

    return receiver_soprf_output;

}




