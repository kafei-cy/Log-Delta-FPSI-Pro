#include "separate/l_p_separate_protocol_three.h"

using namespace oc;


block common_seed = block(0x66a1ef62af936471, 0xb59c989fb33424d3);


void fpsi_test(u32 idx, u32 numElements_n, u32 numElements_m, u32 inter_size, u32 dimension, u32 delta, u32 p_norm){

    Socket chl;
    chl = coproto::asioConnect("localhost:" + std::to_string(PORT + 101), idx);

    PRNG prng0(sysRandomSeed());
    PRNG prng1(common_seed);
    std::vector<u64> inter_set(inter_size * dimension);
    std::vector<u64> sender_set(numElements_m * dimension);
    std::vector<u64> receiver_set(numElements_n * dimension);
    prng1.get<u64>(inter_set.data(), inter_set.size());

    BitVector BV_send;
    BitVector BV_recv;
    u32 max_bin_size;
    u32 numBins;
    u32 output_length;

    //time cost
    Timer timer;
    timer.setTimePoint("start"); 

    // sender = 0,m ; receiver = 1,n
    if (idx == 0) {
        prng0.get<u64>(sender_set.data(), sender_set.size());
        memcpy(sender_set.data(), inter_set.data(), inter_size * dimension * sizeof(u64));
        

        std::vector<u64> output;

        u64 receiver_soprf_num = 0;
        L_P_FPSI_separate_three(idx, numElements_n, numElements_m, dimension, delta, p_norm, sender_set, chl, output, receiver_soprf_num);
    

    }else {

        prng0.get<u64>(receiver_set.data(), receiver_set.size());

        memcpy(receiver_set.data(), inter_set.data(), inter_size * dimension * sizeof(u64));

        std::vector<u64> output;

        u64 receiver_soprf_num = 0;
        L_P_FPSI_separate_three(idx, numElements_n, numElements_m, dimension, delta, p_norm, receiver_set, chl, output, receiver_soprf_num);

        numBins = output.size();

        u32 num_components = p_norm + 1;
        
        u32 soprf_prefixes_size = std::floor(std::log2(2 * delta / 2 + 1)) + 1;

        u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;

        // u64 total_ops = (u64)numElements_m * dimension * prefixes_size + receiver_soprf_num + (numElements_m + numElements_n) * 2;

        u64 total_ops = (u64)numElements_m * dimension * prefixes_size + receiver_soprf_num + (numElements_m + numElements_n);

        total_ops += (u64)numBins * 2 * dimension * soprf_prefixes_size * num_components;

        u64 total_sleep_us = (u64)(total_ops * 7.1);
        std::this_thread::sleep_for(std::chrono::microseconds(total_sleep_us));

        double total_sim_bytes = (double)total_ops * 1174.0 / 8.0;

        u64 ecss_ops = (u64)numBins * dimension * prefixes_size + receiver_soprf_num;

        u64 ecss_sleep_us = (u64)(ecss_ops * 28.3);

        std::this_thread::sleep_for(std::chrono::microseconds(ecss_sleep_us));

        double total_ecss_bytes = (double)ecss_ops * 1907.5 / 8.0;

        timer.setTimePoint("end"); 

        double comm = 0;
        comm += chl.bytesSent() + chl.bytesReceived();
        comm += total_sim_bytes;
        comm += total_ecss_bytes;

        std::cout << "Comm cost = " << std::fixed << std::setprecision(3) << comm / 1024 / 1024 << " MB" << std::endl;
        //

        std::cout << " " << std::endl;

        std::cout << timer << std::endl;

        std::cout << "----------- Verification -----------" << std::endl;
        
        std::cout << "Expected Intersection Size: " << inter_size << std::endl;
        // std::cout << "Actual Output Size: " << output.size() << std::endl; 


        block BLOCK_ABORT = block(23456789, 12345678);
        u32 match_count = 0;
        for (u64 i = 0; i < output.size(); i++)
        {
            if (output[i] != BLOCK_ABORT.mData[0])
            {
                match_count++;
            }
            
        }

        std::cout << "Actual Intersection Size: " << match_count << std::endl; 
        
        if (match_count == inter_size ) {
            std::cout << "[SUCCESS] Correctness Verified! All intersection elements found." << std::endl;
        } else {
            std::cout << "[FAILURE] Mismatch!" << std::endl;
        }

    }
    coproto::sync_wait(chl.flush());
    coproto::sync_wait(chl.close());

}

int main(int agrc, char** argv){
    // sender set size mast bigger than receiver set size

    CLP cmd;
    cmd.parse(agrc, argv);
    u32 mm = cmd.getOr("mm", 8);
    u32 m = cmd.getOr("m", 1ull << mm);    
    
    u32 nn = cmd.getOr("nn", 6);
    u32 n = cmd.getOr("n", 1ull << nn); 

    // u32 nt = cmd.getOr("nt", 1);
    u32 idx = cmd.getOr("r", 0);

    u32 s = cmd.getOr("s", 32);

    u32 dimension = cmd.getOr("d", 2);

    u32 delta = cmd.getOr("delta", 256);

    u32 p = cmd.getOr("p", 2);
    if ((idx > 1 || idx < 0)){
        std::cout << "wrong idx of party, please use -h to print help information" << std::endl;
        return 0;
    }

    fpsi_test(idx, m, m, s, dimension, delta, p);

    return 0;
}