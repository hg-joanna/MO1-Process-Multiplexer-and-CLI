#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#include "Instruction.h"
#include "Process1.h"

struct Core {
    int id;
    std::shared_ptr<Process> assigned;
    bool busy;
};

// A point-in-time copy of scheduler state for display purposes (screen -ls,
// report-util). Process objects are referenced by shared_ptr so they stay
// alive and queryable even if they finish or move between queues while the
// caller is still rendering this snapshot.
struct SchedulerSnapshot {
    int numCores = 0;
    int coresUsed = 0;
    std::vector<std::shared_ptr<Process>> allProcessesInOrder; // all known processes, creation order
    std::vector<std::shared_ptr<Process>> finishedInOrder;
};

class Scheduler {
public:
    explicit Scheduler(int numCores);
    ~Scheduler();

    void initialize(const std::string& outputDir, int delayPerExec);
    void setSchedulerParams(const std::string& algo, int quantum, int freq, int minI, int maxI);
    void createProcesses(int count, int instructionsPerProcess);

    void start();
    void shutdown();
    bool allFinished() const;

    std::shared_ptr<Process> findProcess(const std::string& name) const;
    void spawnNewProcess(const std::string& name, int minIns, int maxIns);

    void startBatchGeneration();
    void stopBatchGeneration();
    void generateReportUtil(const std::string& filepath) const;

    SchedulerSnapshot getSnapshot() const;

private:
    std::vector<Core> cores_;
    std::vector<std::shared_ptr<Process>> allProcesses_;
    std::queue<std::shared_ptr<Process>> readyQueue_;
    std::vector<std::shared_ptr<Process>> finished_;
    std::vector<std::shared_ptr<Process>> sleeping_; // processes waiting out a SLEEP

    std::vector<std::thread> workerThreads_;
    std::thread schedulerThread_;
    std::thread clockThread_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool shutdownRequested_;

    std::string outputDir_ = "process_logs";
    int delayPerExec_ = 0;

    // Config parameters
    std::string schedulerAlgo_ = "fcfs";
    int quantumCycles_ = 5;
    int batchFreq_ = 1;
    int minIns_ = 10;
    int maxIns_ = 100;

    bool batchGenerating_ = false;
    std::atomic<int> runningProcessCounter_{1};

    // The single discrete simulation clock referenced by the spec's
    // "while (<OS is running>) { cpuCycles++; }" pseudocode. Everything
    // tick-based - inter-instruction delay, SLEEP duration, the round-robin
    // quantum, and batch-process-freq - is measured against this counter
    // rather than wall-clock time.
    std::atomic<uint64_t> cpuTick_{0};
    static constexpr int kTickDurationMs = 1;

    void schedulerLoop();
    void coreWorkerLoop(int coreId);
    void clockLoop();
    void wakeSleepingProcesses(uint64_t currentTick);

    std::vector<Instruction> generateProgram(int instructionCount, const std::string& processName) const;
    void generateLoopBody(std::vector<Instruction>& out, int& budget, int depth, const std::string& processName) const;
};