#include "interval_fuzzy_matching/ss_ifmat.h"

using namespace oc;

//ssIFmat = opprf + ssPEQT
void ssIFmatSender(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, BitVector &output){

    //from protocol phase 9
    //input is Rand^S_u
    //Sender as opprf's receiver

    //get \delta^p
    u32 prefix_path_size =  ipow((u64)delta, p_norm);

    //real use delta^p / 2
    u64 single_element_prefixes_size = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) + 1;
    u64 opprf_input_size = numBins * single_element_prefixes_size;
    //opprf's input must be block
    std::vector<block> opprf_input(opprf_input_size);
    std::vector<block> opprf_output(opprf_input_size);

    std::vector<u64> opprf_use_set(input_set);
    for (u64 i = 0; i < numBins; i++)
    {
        std::vector<block> prefixes;
        u64 select_element = opprf_use_set[i];
        prefix_path_plus(select_element, single_element_prefixes_size, prefixes);

        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            std::vector<u8> buffer(sizeof(block) + sizeof(u64));

            memcpy(buffer.data(), &prefixes[j], sizeof(block));
            memcpy(buffer.data() + sizeof(block), &i, sizeof(u64)); 
            
            block salted_key = Hash::BytesToBlock(buffer);
            
            opprf_input[index] = salted_key;
        }
        

    }
    
    opprfRecv(opprf_input, chl, opprf_output);

    //for ssPEQT
    u64 ssPEQT_input_szie = opprf_input_size;
    mMatrix<u8> ssPEQT_input(ssPEQT_input_szie, sizeof(u64));
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < ssPEQT_input_szie; i++)
    {
        u64 temp = opprf_output[i].mData[0];
        memcpy(&ssPEQT_input(i, 0), &temp, sizeof(u64));
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTsend(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

    //get output
    output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u8 temp = 0;
        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            temp ^= ssPEQT_output[index];
        }
        output[i] = temp;
    }
    


}



void ssIFmatReceiver(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, BitVector &output){

    PRNG prng(sysRandomSeed());
    //from protocol phase 9
    //input is Rand^R_u
    //Receiver as opprf's sender 
    //has opprf key and opprf value

    //leave enough space
    u32 prefix_path_size =  ipow((u64)delta, p_norm);

    u64 max_prefixes_per_item = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) * 2 + 50; 
    
    u64 max_possible_size = (u64)input_set.size() * max_prefixes_per_item;

    std::vector<block> opprf_keys(max_possible_size);
    std::vector<block> opprf_values(max_possible_size);

    // get value
    std::vector<block> value(numBins);
    prng.get<block>(value.data(), value.size());

    u64 delta_p = prefix_path_size;
    u64 opprf_real_key_size = 0;
    std::vector<u64> opprf_use_set(input_set);
    for (u64 i = 0; i < numBins; i++)
    {
        std::vector<block> prefixes;
        u64 select_element = opprf_use_set[i];
        u64 start = 0 - select_element;
        u64 end = delta_p - select_element;
        prefix_trie(start, end, prefixes);

        u64 prefixes_size = prefixes.size();
        for (u64 j = 0; j < prefixes_size; j++)
        {
            // for debug
            if (opprf_real_key_size >= max_possible_size) {
                    throw std::runtime_error("IFmat OPPRF input buffer overflow! Increase estimation.");
            }
            std::vector<u8> buffer(sizeof(block) + sizeof(u64));
            memcpy(buffer.data(), &prefixes[j], sizeof(block));
            memcpy(buffer.data() + sizeof(block), &i, sizeof(u64));
            
            block salted_key = Hash::BytesToBlock(buffer);
            opprf_keys[opprf_real_key_size] = salted_key;
            opprf_values[opprf_real_key_size] = value[i];

            opprf_real_key_size++;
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
    

    //for ssPEQT
    u64 single_element_prefixes_size = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) + 1;
    u64 ssPEQT_input_size = numBins * single_element_prefixes_size;
    mMatrix<u8> ssPEQT_input(ssPEQT_input_size, sizeof(u64));
    for (u64 i = 0; i < numBins; i++) {

        u64 target_val = value[i].mData[0];
        for (u64 j = 0; j < single_element_prefixes_size; j++) {
            
            u64 flat_idx = i * single_element_prefixes_size + j;
            memcpy(&ssPEQT_input(flat_idx, 0), &target_val, sizeof(u64));
        }
    }

    BitVector ssPEQT_output;
    //for u64, keyBitLength is 64
    u32 keyBitLength = 64;
    ssPEQTrecv(keyBitLength, ssPEQT_input, ssPEQT_output, chl);

    output.resize(numBins);

    //get output
    output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u8 temp = 0;
        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            temp ^= ssPEQT_output[index];
        }
        output[i] = temp;
    }
}


//IFmat = opprf + PEQT
void IFmatSender(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set){

    //from protocol phase 9
    //input is Rand^S_u
    //Sender as opprf's receiver

    //get \delta^p
    u32 prefix_path_size =  ipow((u64)delta, p_norm);

    //real use delta^p / 2
    u64 single_element_prefixes_size = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) + 1;
    u64 opprf_input_size = numBins * single_element_prefixes_size;
    //opprf's input must be block
    std::vector<block> opprf_input(opprf_input_size);
    std::vector<block> opprf_output(opprf_input_size);

    std::vector<u64> opprf_use_set(input_set);
    for (u64 i = 0; i < numBins; i++)
    {
        std::vector<block> prefixes;
        u64 select_element = opprf_use_set[i];
        prefix_path_plus(select_element, single_element_prefixes_size, prefixes);

        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            std::vector<u8> buffer(sizeof(block) + sizeof(u64));

            memcpy(buffer.data(), &prefixes[j], sizeof(block));
            memcpy(buffer.data() + sizeof(block), &i, sizeof(u64)); 
            
            block salted_key = Hash::BytesToBlock(buffer);
            
            opprf_input[index] = salted_key;
        }
        

    }
    
    opprfRecv(opprf_input, chl, opprf_output);

    //for PEQT
    u64 numPEQTs = opprf_input_size;

    runDdhPeqtSender(numPEQTs, chl, opprf_output);


}



void IFmatReceiver(u32 numBins, u32 delta, u32 dimension, u32 p_norm, Socket &chl, std::vector<u64> &input_set, BitVector &output){

    PRNG prng(sysRandomSeed());
    //from protocol phase 9
    //input is Rand^R_u
    //Receiver as opprf's sender 
    //has opprf key and opprf value

    //leave enough space
    u32 prefix_path_size =  ipow((u64)delta, p_norm);

    u64 max_prefixes_per_item = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) * 2 + 50; 
    
    u64 max_possible_size = (u64)input_set.size() * max_prefixes_per_item;

    std::vector<block> opprf_keys(max_possible_size);
    std::vector<block> opprf_values(max_possible_size);

    // get value
    std::vector<block> value(numBins);
    prng.get<block>(value.data(), value.size());

    u64 delta_p = prefix_path_size;
    u64 opprf_real_key_size = 0;
    std::vector<u64> opprf_use_set(input_set);
    for (u64 i = 0; i < numBins; i++)
    {
        std::vector<block> prefixes;
        u64 select_element = opprf_use_set[i];
        u64 start = 0 - select_element;
        u64 end = delta_p - select_element;
        prefix_trie(start, end, prefixes);

        u64 prefixes_size = prefixes.size();
        for (u64 j = 0; j < prefixes_size; j++)
        {
            // for debug
            if (opprf_real_key_size >= max_possible_size) {
                    throw std::runtime_error("IFmat OPPRF input buffer overflow! Increase estimation.");
            }
            std::vector<u8> buffer(sizeof(block) + sizeof(u64));
            memcpy(buffer.data(), &prefixes[j], sizeof(block));
            memcpy(buffer.data() + sizeof(block), &i, sizeof(u64));
            
            block salted_key = Hash::BytesToBlock(buffer);
            opprf_keys[opprf_real_key_size] = salted_key;
            opprf_values[opprf_real_key_size] = value[i];

            opprf_real_key_size++;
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
    

    //for PEQT
    u64 single_element_prefixes_size = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) + 1;
    u64 numPEQTs = numBins * single_element_prefixes_size;

    std::vector<block> peqt_input(numPEQTs);
    for (u64 i = 0; i < numBins; i++) {

        block target_val = value[i];
        for (u64 j = 0; j < single_element_prefixes_size; j++) {
            
            u64 flat_idx = i * single_element_prefixes_size + j;
            peqt_input[flat_idx] = target_val;
        }
    }

    BitVector peqt_output(numPEQTs);

    runDdhPeqtReceiver(numPEQTs, chl, peqt_input, peqt_output);

    output.resize(numBins);

    //get output
    output.resize(numBins);
    for (u64 i = 0; i < numBins; i++)
    {
        u8 temp = 0;
        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            temp ^= peqt_output[index];
        }
        output[i] = temp;
    }
}