#include "ConfigParser.h"
#include "Utils.h"
#include <fstream>
#include <sstream>
#include <iostream>

ConfigParser::ConfigParser(const std::string& filename) : m_filename(filename) {}
ConfigParser::~ConfigParser() {}

bool ConfigParser::parse(Config& config) {
    std::ifstream file(m_filename);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open configuration file: " << m_filename << "\n";
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        line = utils::trim(line);
        if (line.empty() || line[0] == '#') continue;

        std::stringstream ss(line);
        std::string key;
        ss >> key;

        if (key == "num-cpu") {
            ss >> config.num_cpu;
        } else if (key == "scheduler") {
            std::string algo;
            ss >> algo;
            if (!algo.empty() && algo.front() == '"') algo.erase(0, 1);
            if (!algo.empty() && algo.back() == '"') algo.pop_back();
            config.scheduler_algo = algo;
        } else if (key == "quantum-cycles") {
            ss >> config.quantum_cycles;
        } else if (key == "batch-process-freq") {
            ss >> config.batch_process_freq;
        } else if (key == "min-ins") {
            ss >> config.min_ins;
        } else if (key == "max-ins") {
            ss >> config.max_ins;
        } else if (key == "delay-per-exec") {
            ss >> config.delay_per_exec;
        }
    }

    config.isInitialized = true;
    file.close();
    return true;
}