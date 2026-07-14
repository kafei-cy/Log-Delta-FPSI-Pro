#include "interval_fuzzy_matching/ss_ifmat.h"

#include <stdexcept>

#include <absl/container/flat_hash_map.h>

using namespace oc;

namespace {

bool sameBlock(const block &lhs, const block &rhs)
{
    return lhs.mData[0] == rhs.mData[0] && lhs.mData[1] == rhs.mData[1];
}

struct BlockHash {
    static u64 mix(u64 x)
    {
        x += 0x9e3779b97f4a7c15ULL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    }

    size_t operator()(const block &b) const noexcept
    {
        return static_cast<size_t>(mix(b.mData[0]) ^ (mix(b.mData[1]) << 1));
    }
};

struct BlockEqual {
    bool operator()(const block &lhs, const block &rhs) const noexcept
    {
        return sameBlock(lhs, rhs);
    }
};

block ifmatKeyBase(u64 binIndex)
{
    return oc::mAesFixedKey.hashBlock(block(0x49464d41544b4559ULL, 0x6c6f6764656c7461ULL) ^ block(binIndex, 0));
}

block hashIFmatKey(const block &key_base, const block &prefix)
{
    return oc::mAesFixedKey.hashBlock(key_base ^ prefix);
}

using KeyValueTable = absl::flat_hash_map<block, block, BlockHash, BlockEqual>;

void insertKeyValueStrict(KeyValueTable &table, const block &key, const block &value)
{
    auto [it, inserted] = table.emplace(key, value);
    if (!inserted && !sameBlock(it->second, value)) {
        throw std::runtime_error("IFmat duplicate key has different values");
    }
}

void exportKeyValueTable(KeyValueTable &table, std::vector<block> &keys, std::vector<block> &values)
{
    keys.clear();
    values.clear();
    keys.reserve(table.size());
    values.reserve(table.size());

    for (const auto &entry : table) {
        keys.push_back(entry.first);
        values.push_back(entry.second);
    }
}

void deduplicateKeyValuePairsStrict(std::vector<block> &keys, std::vector<block> &values)
{
    assert(keys.size() == values.size());

    KeyValueTable table;
    table.reserve(keys.size());

    for (size_t i = 0; i < keys.size(); ++i) {
        insertKeyValueStrict(table, keys[i], values[i]);
    }

    exportKeyValueTable(table, keys, values);
}

void runPeqtSenderWithReceiverDedup(u64 numPEQTs, Socket &chl, std::vector<block> &sender_inputs)
{
    u64 receiverUniqueSize = 0;
    coproto::sync_wait(chl.recv(receiverUniqueSize));

    PRNG prng(sysRandomSeed());
    volePSI::RsOprfSender sender;
    coproto::sync_wait(sender.send(receiverUniqueSize, prng, chl));

    std::vector<block> F_sk_x(numPEQTs);
    if (!sender_inputs.empty()) {
        sender.eval(sender_inputs, F_sk_x);
    }
    coproto::sync_wait(chl.send(F_sk_x));
}

void runPeqtReceiverDedupInputs(u64 numPEQTs, Socket &chl, std::vector<block> &receiver_inputs, BitVector &receiver_outputs)
{
    if (receiver_inputs.size() != numPEQTs) {
        throw std::runtime_error("IFmat PEQT input size mismatch");
    }

    absl::flat_hash_map<block, u64, BlockHash, BlockEqual> uniqueIndex;
    uniqueIndex.reserve(receiver_inputs.size());

    std::vector<block> uniqueInput;
    uniqueInput.reserve(receiver_inputs.size());
    std::vector<u64> remap(receiver_inputs.size());

    for (u64 i = 0; i < receiver_inputs.size(); ++i) {
        auto [it, inserted] = uniqueIndex.emplace(receiver_inputs[i], uniqueInput.size());
        if (inserted) {
            uniqueInput.push_back(receiver_inputs[i]);
        }
        remap[i] = it->second;
    }

    const u64 uniqueSize = uniqueInput.size();
    coproto::sync_wait(chl.send(uniqueSize));

    PRNG prng(sysRandomSeed());
    volePSI::RsOprfReceiver receiver;
    std::vector<block> uniqueF(uniqueSize);
    coproto::sync_wait(receiver.receive(uniqueInput, uniqueF, prng, chl));

    std::vector<block> F_sk_x(numPEQTs);
    coproto::sync_wait(chl.recv(F_sk_x));

    receiver_outputs.resize(numPEQTs);
    for (u64 i = 0; i < numPEQTs; ++i) {
        receiver_outputs[i] = (F_sk_x[i] == uniqueF[remap[i]]);
    }
}

} // namespace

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
    std::vector<block> prefixes;
    prefixes.reserve(single_element_prefixes_size);
    for (u64 i = 0; i < numBins; i++)
    {
        block key_base = ifmatKeyBase(i);
        u64 select_element = opprf_use_set[i];
        prefix_path_plus(select_element, single_element_prefixes_size, prefixes);

        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            opprf_input[index] = hashIFmatKey(key_base, prefixes[j]);
        }
        

    }
    
    opprfRecv(opprf_input, chl, opprf_output);

    //for ssPEQT
    u64 ssPEQT_input_szie = opprf_input_size;
    u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_input_szie);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(ssPEQT_input_szie, keyByteLength, AllocType::Uninitialized);
    //for ssPEQT, must use Matrix
    for (u64 i = 0; i < ssPEQT_input_szie; i++)
    {
        setSSPEQTMatrixRow(ssPEQT_input, i, opprf_output[i].mData[0], keyByteLength);
    }

    BitVector ssPEQT_output;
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
    std::vector<block> prefixes;
    prefixes.reserve(max_prefixes_per_item);
    for (u64 i = 0; i < numBins; i++)
    {
        block key_base = ifmatKeyBase(i);
        u64 select_element = opprf_use_set[i];
        u64 start = 0 - select_element;
        u64 end = delta_p - select_element;
        prefixes.clear();
        prefix_trie(start, end, prefixes);

        u64 prefixes_size = prefixes.size();
        for (u64 j = 0; j < prefixes_size; j++)
        {
            if (opprf_real_key_size >= max_possible_size) {
                throw std::runtime_error("IFmat OPPRF input buffer overflow! Increase estimation.");
            }
            block salted_key = hashIFmatKey(key_base, prefixes[j]);
            opprf_keys[opprf_real_key_size] = salted_key;
            opprf_values[opprf_real_key_size] = value[i];
            ++opprf_real_key_size;
        }
    }
    opprf_keys.resize(opprf_real_key_size);
    opprf_values.resize(opprf_real_key_size);

    deduplicateKeyValuePairsStrict(opprf_keys, opprf_values);

    opprfSend(opprf_keys, opprf_values, chl);
    

    //for ssPEQT
    u64 single_element_prefixes_size = std::floor(std::log2(2 * prefix_path_size / 2 + 1)) + 1;
    u64 ssPEQT_input_size = numBins * single_element_prefixes_size;
    u32 keyBitLength = ssPEQTStatKeyBitLength(ssPEQT_input_size);
    u32 keyByteLength = ssPEQTKeyByteLength(keyBitLength);
    mMatrix<u8> ssPEQT_input(ssPEQT_input_size, keyByteLength, AllocType::Uninitialized);
    for (u64 i = 0; i < numBins; i++) {

        u64 target_val = value[i].mData[0];
        for (u64 j = 0; j < single_element_prefixes_size; j++) {
            
            u64 flat_idx = i * single_element_prefixes_size + j;
            setSSPEQTMatrixRow(ssPEQT_input, flat_idx, target_val, keyByteLength);
        }
    }

    BitVector ssPEQT_output;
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
    std::vector<block> prefixes;
    prefixes.reserve(single_element_prefixes_size);
    for (u64 i = 0; i < numBins; i++)
    {
        block key_base = ifmatKeyBase(i);
        u64 select_element = opprf_use_set[i];
        prefix_path_plus(select_element, single_element_prefixes_size, prefixes);

        for (u64 j = 0; j < single_element_prefixes_size; j++)
        {
            u64 index = i * single_element_prefixes_size + j;
            opprf_input[index] = hashIFmatKey(key_base, prefixes[j]);
        }
        

    }
    
    opprfRecv(opprf_input, chl, opprf_output);

    //for PEQT
    u64 numPEQTs = opprf_input_size;

    runPeqtSenderWithReceiverDedup(numPEQTs, chl, opprf_output);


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
    std::vector<block> prefixes;
    prefixes.reserve(max_prefixes_per_item);
    for (u64 i = 0; i < numBins; i++)
    {
        block key_base = ifmatKeyBase(i);
        u64 select_element = opprf_use_set[i];
        u64 start = 0 - select_element;
        u64 end = delta_p - select_element;
        prefixes.clear();
        prefix_trie(start, end, prefixes);

        u64 prefixes_size = prefixes.size();
        for (u64 j = 0; j < prefixes_size; j++)
        {
            if (opprf_real_key_size >= max_possible_size) {
                throw std::runtime_error("IFmat OPPRF input buffer overflow! Increase estimation.");
            }
            block salted_key = hashIFmatKey(key_base, prefixes[j]);
            opprf_keys[opprf_real_key_size] = salted_key;
            opprf_values[opprf_real_key_size] = value[i];
            ++opprf_real_key_size;
        }
    }
    opprf_keys.resize(opprf_real_key_size);
    opprf_values.resize(opprf_real_key_size);

    deduplicateKeyValuePairsStrict(opprf_keys, opprf_values);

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

    BitVector peqt_output;
    runPeqtReceiverDedupInputs(numPEQTs, chl, peqt_input, peqt_output);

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
