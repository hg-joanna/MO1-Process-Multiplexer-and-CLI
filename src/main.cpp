#include <filesystem>
#include <iostream>
#include <string>

#include "Config.h"
#include "ConfigParser.h"
#include "ConsoleManager.h"
#include "Scheduler.h"
#include "Utils.h"

int main() {
    ConsoleManager console;
    std::string line;
    Config globalConfig;
    Scheduler* scheduler = nullptr;

    console.displayHeader();

    while (true) {
        std::cout << "root:\\> ";
        if (!std::getline(std::cin, line)) break;
        line = utils::trim(line);
        if (line.empty()) continue;

        if (line == "exit") {
            if (scheduler && !scheduler->allFinished()) {
                std::cout << "Note: not all processes have finished yet; exiting anyway.\n";
            }
            break;
        } 
        else if (line == "initialize") {
            if (scheduler != nullptr || globalConfig.isInitialized) {
                std::cout << "System already initialized.\n";
                continue;
            }

            ConfigParser parser("config.txt");
            if (parser.parse(globalConfig)) {
                try {
                    std::filesystem::create_directories(globalConfig.output_dir);
                } catch (const std::filesystem::filesystem_error& e) {
                    std::cout << "Warning: could not create output directory '" << globalConfig.output_dir
                              << "': " << e.what() << "\n";
                }
                
                // Initialize the scheduler thread engine dynamically using config parameters
                scheduler = new Scheduler(globalConfig.num_cpu);
                scheduler->initialize(globalConfig.output_dir, globalConfig.delay_per_exec);
                scheduler->setSchedulerParams(globalConfig.scheduler_algo, globalConfig.quantum_cycles, 
                                            globalConfig.batch_process_freq, globalConfig.min_ins, globalConfig.max_ins);

                std::cout << "System initialized successfully via config.txt!\n";
                std::cout << "CPU Cores allocated: " << globalConfig.num_cpu 
                          << " | Policy configuration: " << globalConfig.scheduler_algo << "\n\n";

                scheduler->start();
            } else {
                std::cout << "Failed to initialize setup parameters from config.txt.\n";
            }
            continue;
        }

        // Security Wall guard checking if system is initialized
        if (scheduler == nullptr || !globalConfig.isInitialized) {
            std::cout << "Error: System not initialized. Please run 'initialize' first.\n";
            continue;
        }

        if (line == "screen -ls") {
            console.printScreenLs(*scheduler);
        } 
        else if (line.rfind("screen -s ", 0) == 0) {
            std::string procName = line.substr(10);
            
            // Safety check: Don't spawn duplicate names
            if (scheduler->findProcess(procName) != nullptr) {
                std::cout << "Error: Process screen with name '" << procName << "' already exists.\n";
                continue;
            }

            // Spawn the process with a randomized instruction count from configuration parameters
            scheduler->spawnNewProcess(procName, globalConfig.min_ins, globalConfig.max_ins);
            
            // Move user directly into the active interactive screen sub-shell
            console.clearScreen();
            console.runSubScreen(scheduler->findProcess(procName));
        } else if (line.rfind("screen -r ", 0) == 0) {
                std::string procName = line.substr(10);
                auto proc = scheduler->findProcess(procName);
                
                if (proc == nullptr) {
                    std::cout << "Process " << procName << " not found.\n";
                } else if (proc->state.load() == ProcState::FINISHED) {
                    std::cout << "Process " << procName << " has already finished execution and cannot be accessed.\n";
                } else {
                    console.clearScreen();
                    console.runSubScreen(proc);
                }
        } else if (line == "scheduler-start") {
            scheduler->startBatchGeneration();
        } 
        else if (line == "scheduler-stop") {
            scheduler->stopBatchGeneration();
        } 
        else if (line == "report-util") {
            // Generating report log dump directly to local project workspace root
            scheduler->generateReportUtil("csopesy-log.txt");
        }
        else {
            std::cout << "Unknown command. Available commands: initialize, screen -s <name>, screen -r <name>, screen -ls, exit\n";
        }

    }

    if (scheduler != nullptr) {
        scheduler->shutdown();
        delete scheduler;
    }

    std::cout << "Emulator closed.\n";
    return 0;
}