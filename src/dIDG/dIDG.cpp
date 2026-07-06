#include "dIDG/dIDG.h"


using namespace osuCrypto;
namespace cp = coproto;


void dIDGSender(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<block> &id_Q){

    std::vector<std::vector<block>> sender_all_prefix(numElements_m * dimension);
    //use prefix path
    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;

    std::vector<u64> Q_set(input_set);
    for (u64 i = 0; i < numElements_m; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 element = Q_set[index];

            std::vector<block> prefixes;
            
            prefix_path(element, delta, prefixes);

            sender_all_prefix[index] = prefixes;
        }
    }

    //as soprf's sender
    //get f_R_0
    u64 sender_soprf_outputS_sum_size = 0;
    std::vector<std::vector<block>> sender_soprf_outputS(numElements_n * dimension);
    // coproto::sync_wait(chl.recv(sender_soprf_outputS));
    for (u64 i = 0; i < sender_soprf_outputS.size(); i++)
    {
        u64 real_prefixes_size;
        
        coproto::sync_wait(chl.recv(real_prefixes_size));

        sender_soprf_outputS_sum_size += real_prefixes_size;
        sender_soprf_outputS[i].resize(real_prefixes_size);
        coproto::sync_wait(chl.recv(sender_soprf_outputS[i]));
    }



    //as soprf's receiver
    oc::AES ske_receiver;
    ske_receiver.setKey(sk_receiver);

    PRNG prng(sysRandomSeed());
    u64 prefixes_per_item = prefixes_size; 
    
    u64 max_possible_size = numElements_m * dimension * prefixes_per_item;
    std::vector<block> A_map_keys(max_possible_size);
    std::vector<block> A_map_values(max_possible_size);
    std::vector<block> F_sk_values(max_possible_size);

    //get f_S, use receiver's skR
    //f_S_0
    std::vector<std::vector<block>> sender_soprf_outputR(numElements_m * dimension);

    //f_S_1 , give to receiver
    std::vector<std::vector<block>> receiver_soprf_outputR(numElements_m * dimension);

    //receiver as soprf's receiver
    u64 soprf_real_key_size = 0;
    //key = k||
    u32 key_byte_size = sizeof(u64) + sizeof(block);
    for (u64 i = 0; i < numElements_m; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = sender_all_prefix[index].size();

            u64 real_random_value = prng.get<u64>();
            block random = block(real_random_value, 0);

            sender_soprf_outputR[index].resize(real_prefix_size);
            receiver_soprf_outputR[index].resize(real_prefix_size);

            for (u64 v = 0; v < real_prefix_size; v++)
            {
                std::vector<uint8_t> okvs_key_vec(key_byte_size);

                // Key = k || prefix
                block prefix_temp = sender_all_prefix[index][v];
                memcpy(okvs_key_vec.data(), &j, sizeof(u64));
                memcpy(okvs_key_vec.data() + sizeof(u64), &prefix_temp, sizeof(block));

                block final_key = Hash::BytesToBlock(okvs_key_vec);

                A_map_keys[soprf_real_key_size] = final_key;
                A_map_values[soprf_real_key_size] = random;

                F_sk_values[soprf_real_key_size] = ske_receiver.ecbEncBlock(final_key);

                sender_soprf_outputR[index][v] = prng.get<block>();
                // receiver_soprf_outputR[index][v] = F_sk_values[soprf_real_key_size] - sender_soprf_outputR[index][v];

                u64 f_high = F_sk_values[soprf_real_key_size].mData[1];
                u64 f_low  = F_sk_values[soprf_real_key_size].mData[0];
                u64 m_high = sender_soprf_outputR[index][v].mData[1];
                u64 m_low  = sender_soprf_outputR[index][v].mData[0];

                receiver_soprf_outputR[index][v] = block(f_high - m_high, f_low - m_low);

                soprf_real_key_size++;
            }
            
        }
        
    }
    A_map_keys.resize(soprf_real_key_size);
    A_map_values.resize(soprf_real_key_size);
    F_sk_values.resize(soprf_real_key_size);

    //f_S_1
    // coproto::sync_wait(chl.send(receiver_soprf_outputR));
    for (u64 i = 0; i < receiver_soprf_outputR.size(); i++)
    {
        u64 real_prefixes_size = receiver_soprf_outputR[i].size();
        
        coproto::sync_wait(chl.send(real_prefixes_size));
        coproto::sync_wait(chl.send(receiver_soprf_outputR[i]));
    }
    

    //Remove duplicate elements
    std::unordered_map<block, block> unique_prefix_map;

    std::vector<block> final_okvs_keys;
    std::vector<block> final_okvs_values;
    final_okvs_keys.reserve(soprf_real_key_size);
    final_okvs_values.reserve(soprf_real_key_size);

    for (u64 k = 0; k < soprf_real_key_size; k++) 
    {
        block key = A_map_keys[k];    
        block val = A_map_values[k];  

        if (unique_prefix_map.find(key) == unique_prefix_map.end()) 
        {
            unique_prefix_map[key] = val;
            
            final_okvs_keys.push_back(key);
            final_okvs_values.push_back(val);
        }else{

            // pad B to size = dnl'
            block dummy_key = prng.get<block>();

            u64 dummy_rand_val = prng.get<u64>();
            block dummy_val = block(dummy_rand_val, 0);

            final_okvs_keys.push_back(dummy_key);
            final_okvs_values.push_back(dummy_val);

        }
    }

    // compute block(Pid_S, 0)
    std::vector<block> pid_S(numElements_m);

    for (u64 i = 0; i < numElements_m; i++)
    {
        block current_pid = block(0, 0);
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = sender_all_prefix[index].size();

            u64 v = 0;
            std::vector<uint8_t> okvs_key_vec(key_byte_size);

            block prefix_temp = sender_all_prefix[index][v];

            memcpy(okvs_key_vec.data(), &j, sizeof(u64));

            memcpy(okvs_key_vec.data() + sizeof(u64), &prefix_temp, sizeof(block));

            block final_key = Hash::BytesToBlock(okvs_key_vec);

            if (unique_prefix_map.find(final_key) != unique_prefix_map.end()) {
                block val_block = unique_prefix_map[final_key];          
                
                current_pid += val_block;

            }
        }
        pid_S[i] = current_pid;
    }



    //dIDG phase 5
    //construct A' = {x, y||0 + F_skS(x)}
    //use the F_skS_values
    oc::AES ske_sender;
    ske_sender.setKey(sk_sender);
    std::vector<block> used_okvs_keys(soprf_real_key_size);
    std::vector<block> used_okvs_values(soprf_real_key_size);

    for (u64 i = 0; i < soprf_real_key_size; i++)
    {
        used_okvs_keys[i] = final_okvs_keys[i];
        block sender_F_sk_x = ske_sender.ecbEncBlock(used_okvs_keys[i]);
        used_okvs_values[i] = final_okvs_values[i] + sender_F_sk_x;
    }
    
    //start OKVS
    //as okvs sender
    u64 sender_key_size = soprf_real_key_size;
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(sender_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size_S = mPaxos_e.size();
    std::vector<block> okvs_S(okvs_size_S);
    mPaxos_e.solve<block>(used_okvs_keys, used_okvs_values, okvs_S, nullptr, 1);

    coproto::sync_wait(chl.send(sender_key_size));
    coproto::sync_wait(chl.send(okvs_S));

    //dIDG phase 10
    //as okvs receiver

    u64 receiver_key_size;
    coproto::sync_wait(chl.recv(receiver_key_size));
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size_R = mPaxos_d.size();
    
    std::vector<block> okvs_R(okvs_size_R);
    coproto::sync_wait(chl.recv(okvs_R));

    std::vector<block> okvs_output(soprf_real_key_size);
    mPaxos_d.decode<block>(A_map_keys, okvs_output, okvs_R, 1);

    //get r^S_i,k,v
    std::vector<block> prepare_ecss_input(soprf_real_key_size);
    u64 okvs_index = 0;
    for (u64 i = 0; i < numElements_m; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = sender_all_prefix[index].size();
            for (u64 v = 0; v < real_prefix_size; v++)
            {
                u64 val_high = okvs_output[okvs_index].mData[1] - sender_soprf_outputR[index][v].mData[1];
                u64 tag = okvs_output[okvs_index].mData[0] - sender_soprf_outputR[index][v].mData[0];
                
                prepare_ecss_input[okvs_index] = block(val_high, tag); 
                okvs_index++;
            }
            
        }
        
    }

    //dIDG phase 11
    //as ecss's receiver

    // f_R_0 = sender_soprf_outputS;

    std::vector<block> sigma_R_0(numElements_n);
    std::vector<block> sigma_R_apostrophe(numElements_n);
    std::vector<block> real_ecss_input(sender_soprf_outputS_sum_size);

    u64 count_ecss_input = 0;
    for (u64 i = 0; i < numElements_n; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = sender_soprf_outputS[index].size();
            for (u64 v = 0; v < real_prefix_size; v++)
            {
                u64 temp1 = 0 - sender_soprf_outputS[index][v].mData[1];
                u64 temp0 =  sender_soprf_outputS[index][v].mData[0];

                real_ecss_input[count_ecss_input] = block(temp1, temp0);
                count_ecss_input++;
            }
            
        }
        
    }

    // receiver every element has different prefixes size
    // we can use ideal ecss, because sOPRF is ideal, we should keep dIDG is ideal function

    std::vector<block> receiver_ecss_input(count_ecss_input);
    coproto::sync_wait(chl.recv(receiver_ecss_input));

    RunIdealECSS(numElements_n, dimension, sender_soprf_outputS, real_ecss_input, receiver_ecss_input, sigma_R_0, sigma_R_apostrophe);

    coproto::sync_wait(chl.send(sigma_R_apostrophe));

    // actually, you can use secure ecss after padding the ecss_input with same prefixes size pre element
    // receiver_ecss(real_ecss_input, numElements_n, delta, dimension, chl, sigma_R_0);


    // dIDG phase 12
    // as ecss' sender

    std::vector<block> sigma_S_apostrophe(numElements_m);

    coproto::sync_wait(chl.send(prepare_ecss_input));

    coproto::sync_wait(chl.recv(sigma_S_apostrophe));


    // sender_ecss(prepare_ecss_input, numElements_m, delta, dimension, chl, sigma_S_apostrophe);

    //dIDG phase 13
    //compute sigma_S_0
    std::vector<block> sigma_S_0(numElements_m);
    for (u64 i = 0; i < numElements_m; i++)
    {
        u64 real_sum = sigma_S_apostrophe[i].mData[0] + pid_S[i].mData[1];
        sigma_S_0[i] = block(0, real_sum);
    }
    
    //dIDG phase 14
    oc::AES ske_last;
    block last_key = prng.get<block>();
    ske_last.setKey(last_key);

    std::vector<block> sigma_S_1(numElements_m);
    coproto::sync_wait(chl.recv(sigma_S_1));

    std::vector<block> sigma_R_1(numElements_n);
    coproto::sync_wait(chl.recv(sigma_R_1));


    std::vector<block> rho_S_0(numElements_m);
    std::vector<block> rho_S_1(numElements_m);
    for (u64 i = 0; i < numElements_m; i++)
    {
        block temp = sigma_S_0[i] + sigma_S_1[i];
        block rho_S_sum = ske_last.ecbEncBlock(temp);

        block mask = prng.get<block>();
        rho_S_0[i] = mask;
        rho_S_1[i] = rho_S_sum - mask;

    }


    std::vector<block> rho_R_0(numElements_n);
    std::vector<block> rho_R_1(numElements_n);
    for (u64 i = 0; i < numElements_n; i++)
    {
        block temp = sigma_R_0[i] + sigma_R_1[i];
        block rho_R_sum = ske_last.ecbEncBlock(temp);

        block mask = prng.get<block>();
        rho_R_0[i] = mask;
        rho_R_1[i] = rho_R_sum - mask;

    }

    coproto::sync_wait(chl.send(rho_S_1));
    coproto::sync_wait(chl.send(rho_R_1));
    
    //dIDG phase 15
    coproto::sync_wait(chl.send(rho_S_0));

    coproto::sync_wait(chl.send(rho_R_0));

    std::vector<block> theta_S_0(numElements_m);
    coproto::sync_wait(chl.recv(theta_S_0));

    std::vector<block> theta_R_0(numElements_n);
    coproto::sync_wait(chl.recv(theta_R_0));

    //dIDG phase 16
    //ideal function, receiver already has the theta_R_0
    // coproto::sync_wait(chl.send(theta_R_0));
    std::vector<block> theta_S_1(numElements_m);
    coproto::sync_wait(chl.recv(theta_S_1));


    //dIDG phase 17
    id_Q.resize(numElements_m);
    for (u64 i = 0; i < numElements_m; i++)
    {
        id_Q[i] = theta_S_0[i] + theta_S_1[i];
    }
    



}



void dIDGReceiver(u32 numElements_m, u32 numElements_n, u32 delta, u32 dimension, Socket &chl, std::vector<u64> &input_set, std::vector<block> &id_W, u64 &receiver_soprf_num){
    
    std::vector<std::vector<block>> receiver_all_prefix(numElements_n * dimension);
    // use prefix path
    u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
    receiver_soprf_num = 0;

    std::vector<u64> W_set(input_set);
    for (u64 i = 0; i < numElements_n; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 element = W_set[index];

            u64 start = (element > delta) ? (element - delta) : 0; 
            u64 end = element + delta;

            std::vector<block> prefixes;
            
            prefix_trie(start, end, prefixes);

            receiver_all_prefix[index] = prefixes;
        }
    }

    oc::AES ske_sender;
    ske_sender.setKey(sk_sender);

    PRNG prng(sysRandomSeed());
    u64 max_prefixes_per_item = std::floor(std::log2(2 * delta + 1)) * 2 + 50; 
    
    u64 max_possible_size = numElements_n * dimension * max_prefixes_per_item;
    std::vector<block> B_map_keys(max_possible_size);
    std::vector<block> B_map_values(max_possible_size);
    std::vector<block> F_sk_values(max_possible_size);
    // f_R_0, give it to sender
    std::vector<std::vector<block>> sender_soprf_outputS(numElements_n * dimension);

    // f_R_1
    std::vector<std::vector<block>> receiver_soprf_outputS(numElements_n * dimension);

    // receiver as soprf's receiver
    u64 soprf_real_key_size = 0;
    // key = k||
    u32 key_byte_size = sizeof(u64) + sizeof(block);
    for (u64 i = 0; i < numElements_n; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = receiver_all_prefix[index].size();

            u64 real_random_value = prng.get<u64>();
            block random = block(real_random_value, 0);

            sender_soprf_outputS[index].resize(real_prefix_size);
            receiver_soprf_outputS[index].resize(real_prefix_size);
            for (u64 v = 0; v < real_prefix_size; v++)
            {
                // for debug
                if (soprf_real_key_size >= max_possible_size) {
                        throw std::runtime_error("OPPRF input buffer overflow! Increase estimation.");
                }
                std::vector<uint8_t> okvs_key_vec(key_byte_size);

                // Key = k || prefix
                block prefix_temp = receiver_all_prefix[index][v];
                memcpy(okvs_key_vec.data(), &j, sizeof(u64));
                memcpy(okvs_key_vec.data() + sizeof(u64), &prefix_temp, sizeof(block));

                block final_key = Hash::BytesToBlock(okvs_key_vec);

                B_map_keys[soprf_real_key_size] = final_key;
                B_map_values[soprf_real_key_size] = random;

                F_sk_values[soprf_real_key_size] = ske_sender.ecbEncBlock(final_key);

                sender_soprf_outputS[index][v] = prng.get<block>();
                // receiver_soprf_outputS[index][v] = F_sk_values[soprf_real_key_size] - sender_soprf_outputS[index][v];
                u64 f_high = F_sk_values[soprf_real_key_size].mData[1];
                u64 f_low  = F_sk_values[soprf_real_key_size].mData[0];
                u64 m_high = sender_soprf_outputS[index][v].mData[1];
                u64 m_low  = sender_soprf_outputS[index][v].mData[0];

                receiver_soprf_outputS[index][v] = block(f_high - m_high, f_low - m_low);

                soprf_real_key_size++;
            }
            
        }
        
    }
    B_map_keys.resize(soprf_real_key_size);
    B_map_values.resize(soprf_real_key_size);
    F_sk_values.resize(soprf_real_key_size);
    receiver_soprf_num = soprf_real_key_size;
    // f_R_0
    // coproto::sync_wait(chl.send(sender_soprf_outputS.size()));

    for (u64 i = 0; i < sender_soprf_outputS.size(); i++)
    {
        u64 real_prefixes_size = sender_soprf_outputS[i].size();
        
        coproto::sync_wait(chl.send(real_prefixes_size));
        coproto::sync_wait(chl.send(sender_soprf_outputS[i]));
    }
        

    // Remove duplicate elements
    std::unordered_map<block, block> unique_prefix_map;

    std::vector<block> final_okvs_keys;
    std::vector<block> final_okvs_values;
    final_okvs_keys.reserve(soprf_real_key_size);
    final_okvs_values.reserve(soprf_real_key_size);

    for (u64 k = 0; k < soprf_real_key_size; k++) 
    {
        block key = B_map_keys[k];    
        block val = B_map_values[k];  

        if (unique_prefix_map.find(key) == unique_prefix_map.end()) 
        {
            unique_prefix_map[key] = val;
            
            final_okvs_keys.push_back(key);
            final_okvs_values.push_back(val);
        }else{

            // pad B to size = dnl'
            block dummy_key = prng.get<block>();

            u64 dummy_rand_val = prng.get<u64>();
            block dummy_val = block(dummy_rand_val, 0);

            final_okvs_keys.push_back(dummy_key);
            final_okvs_values.push_back(dummy_val);

        }
    }

    // compute block(Pid_R, 0)
    std::vector<block> pid_R(numElements_n);

    for (u64 i = 0; i < numElements_n; i++)
    {
        block current_pid = block(0, 0);
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = receiver_all_prefix[index].size();


            u64 v = 0;
            std::vector<uint8_t> okvs_key_vec(key_byte_size);

            block prefix_temp = receiver_all_prefix[index][v];

            memcpy(okvs_key_vec.data(), &j, sizeof(u64));

            memcpy(okvs_key_vec.data() + sizeof(u64), &prefix_temp, sizeof(block));

            block final_key = Hash::BytesToBlock(okvs_key_vec);

            if (unique_prefix_map.find(final_key) != unique_prefix_map.end()) {
                block val_block = unique_prefix_map[final_key];          
                
                current_pid += val_block;

            }
            
        }
        pid_R[i] = current_pid;
    }
    

    // as soprf's sender
    // use skR
    // get f_S_1
    u64 receiver_soprf_outputR_sum_size = 0;
    std::vector<std::vector<block>> receiver_soprf_outputR(numElements_m * dimension);
    // coproto::sync_wait(chl.recv(receiver_soprf_outputR));
    for (u64 i = 0; i < receiver_soprf_outputR.size(); i++)
    {
        u64 real_prefixes_size;
        coproto::sync_wait(chl.recv(real_prefixes_size));

        receiver_soprf_outputR_sum_size += real_prefixes_size;
        receiver_soprf_outputR[i].resize(real_prefixes_size);
        coproto::sync_wait(chl.recv(receiver_soprf_outputR[i]));
    }

    // dIDG phase 6
    // as okvs receiver

    u64 sender_key_size;
    coproto::sync_wait(chl.recv(sender_key_size));
    volePSI::Baxos mPaxos_d;


    mPaxos_d.init(sender_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));
    u32 okvs_size_S = mPaxos_d.size();
    
    std::vector<block> okvs_S(okvs_size_S);
    coproto::sync_wait(chl.recv(okvs_S));

    std::vector<block> okvs_output(soprf_real_key_size);
    mPaxos_d.decode<block>(B_map_keys, okvs_output, okvs_S, 1);

    // get r^R_i,k,v
    std::vector<block> prepare_ecss_input(soprf_real_key_size);
    u64 okvs_index = 0;
    for (u64 i = 0; i < numElements_n; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = receiver_all_prefix[index].size();
            for (u64 v = 0; v < real_prefix_size; v++)
            {
                // prepare_ecss_input[okvs_index] = okvs_output[okvs_index] - receiver_soprf_outputS[index][v];

                u64 val_high = okvs_output[okvs_index].mData[1] - receiver_soprf_outputS[index][v].mData[1];
                u64 tag = okvs_output[okvs_index].mData[0] - receiver_soprf_outputS[index][v].mData[0];

                prepare_ecss_input[okvs_index] = block(val_high, tag); 

                okvs_index++; 
            }
            
        }
        
    }
    
    


    // for okvs
    // construct B' = {x, y||0 + F_skS(x)}
    // use the F_skR_values
    oc::AES ske_receiver;
    ske_receiver.setKey(sk_receiver);
    std::vector<block> used_okvs_keys(soprf_real_key_size);
    std::vector<block> used_okvs_values(soprf_real_key_size);

    for (u64 i = 0; i < soprf_real_key_size; i++)
    {
        used_okvs_keys[i] = final_okvs_keys[i];
        block receiver_F_sk_x = ske_receiver.ecbEncBlock(used_okvs_keys[i]);
        used_okvs_values[i] =  final_okvs_values[i] + receiver_F_sk_x;
    }



    // dIDG phase 9
    // start OKVS
    // as okvs sender
    u64 receiver_key_size = soprf_real_key_size;
    volePSI::Baxos mPaxos_e;
    mPaxos_e.init(receiver_key_size, binSize, 3, 40, volePSI::PaxosParam::GF128, block(0,0));

    u32 okvs_size_R = mPaxos_e.size();
    std::vector<block> okvs_R(okvs_size_R);
    mPaxos_e.solve<block>(used_okvs_keys, used_okvs_values, okvs_R, nullptr, 1);

    coproto::sync_wait(chl.send(receiver_key_size));
    coproto::sync_wait(chl.send(okvs_R));


    // dIDG phase 11
    // as ecss's sender
    // we need use ideal ecss to keep dIDG is ideal function
    // r^R_i,k,v
    coproto::sync_wait(chl.send(prepare_ecss_input));


    std::vector<block> sigma_R_apostrophe(numElements_n);
    coproto::sync_wait(chl.recv(sigma_R_apostrophe));

    // but if you want use secure ecss, we also implement it:
    // sender_ecss(prepare_ecss_input, numElements_n, delta, dimension, chl, sigma_R_apostrophe);


    //dIDG phase 12

    // f_S_1 = receiver_soprf_outputR;

    std::vector<block> sigma_S_1(numElements_m);
    std::vector<block> sigma_S_apostrophe(numElements_m);
    std::vector<block> real_ecss_input(receiver_soprf_outputR_sum_size);

    u64 count_ecss_input = 0;
    for (u64 i = 0; i < numElements_m; i++)
    {
        for (u64 j = 0; j < dimension; j++)
        {
            u64 index = i * dimension + j;
            u64 real_prefix_size = receiver_soprf_outputR[index].size();
            for (u64 v = 0; v < real_prefix_size; v++)
            {
                u64 temp1 = 0 - receiver_soprf_outputR[index][v].mData[1];
                u64 temp0 =  receiver_soprf_outputR[index][v].mData[0];

                real_ecss_input[count_ecss_input] = block(temp1, temp0);
                count_ecss_input++;
            }
            
        }
        
    }

    std::vector<block> sender_ecss_input(count_ecss_input);
    coproto::sync_wait(chl.recv(sender_ecss_input));

    RunIdealECSS(numElements_m, dimension, receiver_soprf_outputR, real_ecss_input, sender_ecss_input, sigma_S_1, sigma_S_apostrophe);

    coproto::sync_wait(chl.send(sigma_S_apostrophe));

    //dIDG phase 13
    //compute sigma_R_1
    std::vector<block> sigma_R_1(numElements_n);
    for (u64 i = 0; i < numElements_n; i++)
    {
        u64 real_sum = sigma_R_apostrophe[i].mData[0] + pid_R[i].mData[1];
        sigma_R_1[i] = block(0, real_sum);
    }

    //dIDG phase 14
    coproto::sync_wait(chl.send(sigma_S_1));

    coproto::sync_wait(chl.send(sigma_R_1));

    std::vector<block> rho_S_1(numElements_m);
    coproto::sync_wait(chl.recv(rho_S_1));

    std::vector<block> rho_R_1(numElements_n);
    coproto::sync_wait(chl.recv(rho_R_1));


    //dIDG phase 15
    oc::AES ske_last;
    block last_key = prng.get<block>();
    ske_last.setKey(last_key);

    std::vector<block> rho_S_0(numElements_m);
    coproto::sync_wait(chl.recv(rho_S_0));

    std::vector<block> rho_R_0(numElements_n);
    coproto::sync_wait(chl.recv(rho_R_0));

    std::vector<block> theta_S_0(numElements_m);
    std::vector<block> theta_S_1(numElements_m);
    for (u64 i = 0; i < numElements_m; i++)
    {
        block temp = rho_S_0[i] + rho_S_1[i];
        block theta_S_sum = ske_last.ecbEncBlock(temp);

        block mask = prng.get<block>();
        theta_S_0[i] = mask;
        theta_S_1[i] = theta_S_sum - mask;

    }


    std::vector<block> theta_R_0(numElements_n);
    std::vector<block> theta_R_1(numElements_n);
    for (u64 i = 0; i < numElements_n; i++)
    {
        block temp = rho_R_0[i] + rho_R_1[i];
        block theta_R_sum = ske_last.ecbEncBlock(temp);

        block mask = prng.get<block>();
        theta_R_0[i] = mask;
        theta_R_1[i] = theta_R_sum - mask;

    }

    coproto::sync_wait(chl.send(theta_S_0));
    coproto::sync_wait(chl.send(theta_R_0));


    //dIDG phase 16
    //ideal function, receiver already has the theta_R_0
    // coproto::sync_wait(chl.recv(theta_R_0));
    coproto::sync_wait(chl.send(theta_S_1));

    //dIDG phase 18
    id_W.resize(numElements_n);
    for (u64 i = 0; i < numElements_n; i++)
    {
        id_W[i] = theta_R_0[i] + theta_R_1[i];
    }



}