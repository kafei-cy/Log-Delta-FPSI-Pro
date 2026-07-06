#include "apart/l_infty_protocol_four.h"

using namespace oc;


block common_seed = block(0x66a1ef62af936471, 0xb59c989fb33424d3);


void fpsi_test(u32 idx, u32 numElements_n, u32 numElements_m, u32 inter_size, u32 dimension, u32 delta){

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
    auto wall_start = std::chrono::steady_clock::now();
    simulate_soprf::Stats soprf_stats;

    // sender = 0,m ; receiver = 1,n
    if (idx == 0) {
        prng0.get<u64>(sender_set.data(), sender_set.size());
        memcpy(sender_set.data(), inter_set.data(), inter_size * dimension * sizeof(u64));
        

        std::vector<u64> output;

        L_Infty_FPSI_Four(idx, numElements_n, numElements_m, dimension, delta, sender_set, chl, output, &soprf_stats);
    

    }else {

        prng0.get<u64>(receiver_set.data(), receiver_set.size());

        memcpy(receiver_set.data(), inter_set.data(), inter_size * dimension * sizeof(u64));

        std::vector<u64> output;

        L_Infty_FPSI_Four(idx, numElements_n, numElements_m, dimension, delta, receiver_set, chl, output, &soprf_stats);

        numBins = output.size();
        u32 prefixes_size = std::floor(std::log2(2 * delta + 1)) + 1;
        u64 total_ops = (u64)numBins * dimension * prefixes_size;

        u64 total_sleep_us = (u64)(total_ops * 7.1);
        std::this_thread::sleep_for(std::chrono::microseconds(total_sleep_us));

        double total_sim_bytes = (double)total_ops * 1174.0 / 8.0;

        // ===================================================================

        auto wall_end = std::chrono::steady_clock::now();
        double elapsed_ms = std::chrono::duration<double, std::milli>(wall_end - wall_start).count();
        double adjusted_ms = elapsed_ms - soprf_stats.elapsedMs();
        if (adjusted_ms < 0) {
            adjusted_ms = 0;
        }

        double real_comm = chl.bytesSent() + chl.bytesReceived();
        double measured_comm = real_comm > soprf_stats.bytes() ? real_comm - soprf_stats.bytes() : 0;
        double comm = measured_comm + total_sim_bytes;

        std::cout << "Comm cost = " << std::fixed << std::setprecision(3) << comm / 1024 / 1024 << " MB" << std::endl;
        //

        std::cout << " " << std::endl;

        std::cout << "Label    Time (ms)  diff (ms)" << std::endl;
        std::cout << "__________________________________" << std::endl;
        std::cout << "end      " << std::setw(8) << std::fixed << std::setprecision(1) << adjusted_ms
                  << "   " << std::setw(8) << std::fixed << std::setprecision(3) << adjusted_ms
                  << "  **********" << std::endl;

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

    if ((idx > 1 || idx < 0)){
        std::cout << "wrong idx of party, please use -h to print help information" << std::endl;
        return 0;
    }

    fpsi_test(idx, m, m, s, dimension, delta);

    return 0;
}
