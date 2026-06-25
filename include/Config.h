#pragma once
#include <string>

struct Config {
    int num_cpu = 4;
    std::string scheduler_algo = "fcfs";
    int quantum_cycles = 5;
    int batch_process_freq = 1;
    int min_ins = 10;
    int max_ins = 100;
    int delay_per_exec = 10;
    
    // Assignment tracking additions
    int num_processes = 10;
    int instructions_per_process = 100;
    std::string output_dir = "process_logs";
    bool isInitialized = false; 
};