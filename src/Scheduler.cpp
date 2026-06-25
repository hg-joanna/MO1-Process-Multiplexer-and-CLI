#include "Scheduler.h"
#include "Utils.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>

Scheduler::Scheduler(int numCores) : shutdownRequested_(false) {
    cores_.resize(numCores);
    for (int i = 0; i < numCores; ++i) {
        cores_[i].id = i;
        cores_[i].assigned = nullptr;
        cores_[i].busy = false;
    }
}

Scheduler::~Scheduler() {
    shutdown();
}

void Scheduler::initialize(const std::string& outputDir, int delayPerExec) {
    std::lock_guard<std::mutex> lk(mutex_);
    outputDir_ = outputDir;
    delayPerExec_ = delayPerExec;
}

void Scheduler::setSchedulerParams(const std::string& algo, int quantum, int freq, int minI, int maxI) {
    std::lock_guard<std::mutex> lk(mutex_);
    schedulerAlgo_ = algo;
    for (auto& c : schedulerAlgo_) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    quantumCycles_ = quantum;
    batchFreq_ = freq;
    minIns_ = minI;
    maxIns_ = maxI;
}

// Randomly generates a process's program: a flat instruction list mixing
// DECLARE/ADD/SUBTRACT/PRINT/SLEEP and nested FOR loops (up to 3 levels
// deep, per the spec), sized to exactly instructionCount instructions
// (loop bodies count once toward this total, not once per repetition).
std::vector<Instruction> Scheduler::generateProgram(int instructionCount, const std::string& processName) const {
    std::vector<Instruction> program;
    if (instructionCount <= 0) return program;
    int budget = instructionCount;
    generateLoopBody(program, budget, 0, processName);
    return program;
}

void Scheduler::generateLoopBody(std::vector<Instruction>& out, int& budget, int depth, const std::string& processName) const {
    static thread_local std::mt19937 gen(std::random_device{}());
    static const char* kVarNames[] = {"x", "y", "z", "a", "b"};
    const int kVarCount = 5;

    while (budget > 0) {
        // A FOR needs room for itself + ENDFOR + at least one body instruction.
        bool allowFor = depth < 3 && budget >= 3;
        int kind = std::uniform_int_distribution<int>(0, allowFor ? 5 : 4)(gen);

        if (kind == 5) {
            budget -= 2; // reserve FOR + ENDFOR
            int forIndex = static_cast<int>(out.size());
            Instruction forInstr;
            forInstr.op = OpCode::FOR;
            forInstr.repeatCount = std::uniform_int_distribution<int>(2, 4)(gen);
            out.push_back(forInstr);

            int maxBody = std::max(1, std::min(budget, 5));
            int bodyBudget = std::uniform_int_distribution<int>(1, maxBody)(gen);
            bodyBudget = std::min(bodyBudget, budget);
            budget -= bodyBudget;
            generateLoopBody(out, bodyBudget, depth + 1, processName);
            budget += bodyBudget; // leftover (normally 0) goes back to the outer scope

            int endForIndex = static_cast<int>(out.size());
            Instruction endForInstr;
            endForInstr.op = OpCode::ENDFOR;
            out.push_back(endForInstr);

            out[forIndex].jumpTarget = endForIndex + 1;
            out[endForIndex].jumpTarget = forIndex;
            continue;
        }

        std::string var = kVarNames[std::uniform_int_distribution<int>(0, kVarCount - 1)(gen)];
        Instruction instr;

        if (kind == 0) {
            instr.op = OpCode::DECLARE;
            instr.arg1 = var;
            instr.arg2 = std::to_string(std::uniform_int_distribution<int>(0, 100)(gen));
        } else if (kind == 1) {
            instr.op = OpCode::ADD;
            instr.arg1 = var;
            instr.arg2 = var;
            instr.arg3 = std::to_string(std::uniform_int_distribution<int>(1, 10)(gen));
        } else if (kind == 2) {
            instr.op = OpCode::SUBTRACT;
            instr.arg1 = var;
            instr.arg2 = var;
            instr.arg3 = std::to_string(std::uniform_int_distribution<int>(1, 10)(gen));
        } else if (kind == 3) {
            instr.op = OpCode::SLEEP;
            instr.arg1 = std::to_string(std::uniform_int_distribution<int>(1, 5)(gen));
        } else {
            instr.op = OpCode::PRINT;
            if (std::uniform_int_distribution<int>(0, 2)(gen) == 0) {
                instr.arg1 = "Value from: ";
                instr.arg2 = var;
                instr.printConcat = true;
            } else {
                instr.arg1 = "Hello world from " + processName + "!";
            }
        }

        out.push_back(instr);
        budget--;
    }
}

void Scheduler::createProcesses(int count, int instructionsPerProcess) {
    std::lock_guard<std::mutex> lk(mutex_);
    for (int i = 1; i <= count; ++i) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "screen_%02d", i);
        std::string procName(buf);
        auto proc = std::make_shared<Process>(procName, i, instructionsPerProcess);
        proc->instructions = generateProgram(instructionsPerProcess, procName);

        allProcesses_.push_back(proc);
        readyQueue_.push(proc);
    }
}

void Scheduler::start() {
    schedulerThread_ = std::thread(&Scheduler::schedulerLoop, this);
    clockThread_ = std::thread(&Scheduler::clockLoop, this);
    for (size_t i = 0; i < cores_.size(); ++i) {
        workerThreads_.push_back(std::thread(&Scheduler::coreWorkerLoop, this, static_cast<int>(i)));
    }
}

void Scheduler::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (shutdownRequested_) return; // already shut down
        shutdownRequested_ = true;
    }
    cv_.notify_all();

    if (clockThread_.joinable()) clockThread_.join();
    if (schedulerThread_.joinable()) schedulerThread_.join();
    for (auto& th : workerThreads_) {
        if (th.joinable()) th.join();
    }
    workerThreads_.clear();
}

bool Scheduler::allFinished() const {
    std::lock_guard<std::mutex> lk(mutex_);
    for (const auto& proc : allProcesses_) {
        if (proc->state.load() != ProcState::FINISHED) return false;
    }
    return true;
}

std::shared_ptr<Process> Scheduler::findProcess(const std::string& name) const {
    std::lock_guard<std::mutex> lk(mutex_);
    for (auto& proc : allProcesses_) {
        if (proc->name == name) return proc;
    }
    return nullptr;
}

void Scheduler::spawnNewProcess(const std::string& name, int minIns, int maxIns) {
    std::lock_guard<std::mutex> lk(mutex_);

    int lo = minIns, hi = maxIns;
    if (lo > hi) std::swap(lo, hi);
    int randomizedInstructions = lo;
    if (lo < hi) {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(lo, hi);
        randomizedInstructions = dis(gen);
    }

    int nextId = static_cast<int>(allProcesses_.size()) + 1;
    auto proc = std::make_shared<Process>(name, nextId, randomizedInstructions);
    proc->instructions = generateProgram(randomizedInstructions, name);

    allProcesses_.push_back(proc);
    readyQueue_.push(proc);
    cv_.notify_all();
}

void Scheduler::schedulerLoop() {
    while (true) {
        std::unique_lock<std::mutex> lk(mutex_);
        cv_.wait(lk, [&] { return shutdownRequested_ || !readyQueue_.empty(); });
        if (shutdownRequested_ && readyQueue_.empty()) return;

        while (!readyQueue_.empty()) {
            int availableCore = -1;
            for (size_t i = 0; i < cores_.size(); ++i) {
                if (!cores_[i].busy) {
                    availableCore = static_cast<int>(i);
                    break;
                }
            }
            if (availableCore == -1) break; // wait until a core frees up

            auto proc = readyQueue_.front();
            readyQueue_.pop();

            proc->state.store(ProcState::RUNNING);
            cores_[availableCore].assigned = proc;
            cores_[availableCore].busy = true;
            cv_.notify_all();
        }
    }
}

void Scheduler::coreWorkerLoop(int coreId) {
    while (true) {
        std::shared_ptr<Process> proc;
        {
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait(lk, [&] { return shutdownRequested_ || cores_[coreId].assigned != nullptr; });
            if (shutdownRequested_ && cores_[coreId].assigned == nullptr) return;
            proc = cores_[coreId].assigned;
        }

        bool useRR = (schedulerAlgo_ == "rr");
        int quantumUsed = 0;
        uint64_t lastSeenTick = cpuTick_.load();
        StepResult result = StepResult::CONTINUE;
        bool interruptedByShutdown = false;

        proc->beginDispatch(outputDir_);

        while (true) {
            {
                std::unique_lock<std::mutex> lk(mutex_);
                cv_.wait(lk, [&] { return shutdownRequested_ || cpuTick_.load() != lastSeenTick; });
                if (shutdownRequested_) { interruptedByShutdown = true; break; }
                lastSeenTick = cpuTick_.load();
            }

            result = proc->stepTick(coreId, lastSeenTick, delayPerExec_);
            quantumUsed++;

            if (result == StepResult::FINISHED) break;
            if (result == StepResult::SLEEPING) break;
            if (useRR && quantumCycles_ > 0 && quantumUsed >= quantumCycles_) break;
        }

        proc->endDispatch();

        {
            std::lock_guard<std::mutex> lk(mutex_);
            cores_[coreId].assigned = nullptr;
            cores_[coreId].busy = false;

            if (interruptedByShutdown) {
                // Program is exiting; leave the process's state as-is.
            } else if (result == StepResult::FINISHED) {
                finished_.push_back(proc);
            } else if (result == StepResult::SLEEPING) {
                proc->state.store(ProcState::WAITING);
                sleeping_.push_back(proc);
            } else {
                // Round-robin quantum expired: back of the ready queue.
                proc->state.store(ProcState::READY);
                readyQueue_.push(proc);
            }
        }
        cv_.notify_all();
    }
}

void Scheduler::wakeSleepingProcesses(uint64_t currentTick) {
    std::lock_guard<std::mutex> lk(mutex_);
    for (size_t i = 0; i < sleeping_.size();) {
        auto& proc = sleeping_[i];
        if (currentTick >= proc->wakeAtTick.load()) {
            proc->state.store(ProcState::READY);
            readyQueue_.push(proc);
            sleeping_.erase(sleeping_.begin() + static_cast<long>(i));
        } else {
            ++i;
        }
    }
}

// The discrete simulation clock. Everything tick-based - inter-instruction
// delay, SLEEP duration, the round-robin quantum, and batch-process-freq -
// is measured against the counter advanced here, not wall-clock time. A
// small real-world delay per tick keeps the simulation from completing
// instantly, so screen -ls / process-smi can actually observe progress.
void Scheduler::clockLoop() {
    while (true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(kTickDurationMs));

        bool shuttingDown;
        uint64_t tick = 0;
        bool shouldSpawn = false;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            shuttingDown = shutdownRequested_;
            if (!shuttingDown) {
                tick = ++cpuTick_;
                if (batchGenerating_ && batchFreq_ > 0 && tick % static_cast<uint64_t>(batchFreq_) == 0) {
                    shouldSpawn = true;
                }
            }
        }
        if (shuttingDown) return;

        if (shouldSpawn) {
            int n = runningProcessCounter_.fetch_add(1);
            char nameBuf[16];
            std::snprintf(nameBuf, sizeof(nameBuf), n < 10 ? "p0%d" : "p%d", n);
            spawnNewProcess(std::string(nameBuf), minIns_, maxIns_);
        }

        wakeSleepingProcesses(tick);
        cv_.notify_all();
    }
}

void Scheduler::startBatchGeneration() {
    std::lock_guard<std::mutex> lk(mutex_);
    if (batchGenerating_) return;
    batchGenerating_ = true;
    std::cout << "Batch process generator successfully enabled.\n";
}

void Scheduler::stopBatchGeneration() {
    std::lock_guard<std::mutex> lk(mutex_);
    if (!batchGenerating_) return;
    batchGenerating_ = false;
    std::cout << "Batch process generator successfully disabled.\n";
}

SchedulerSnapshot Scheduler::getSnapshot() const {
    std::lock_guard<std::mutex> lk(mutex_);
    SchedulerSnapshot snap;
    snap.numCores = static_cast<int>(cores_.size());
    snap.coresUsed = 0;
    for (const auto& core : cores_) {
        if (core.busy) snap.coresUsed++;
    }
    snap.allProcessesInOrder = allProcesses_;
    snap.finishedInOrder = finished_;
    return snap;
}

void Scheduler::generateReportUtil(const std::string& filepath) const {
    std::ofstream outFile(filepath);
    if (!outFile.is_open()) {
        std::cerr << "Error writing to report destination path.\n";
        return;
    }

    std::lock_guard<std::mutex> lk(mutex_);
    int coresUsed = 0;
    for (const auto& core : cores_) {
        if (core.busy) coresUsed++;
    }
    int totalCores = static_cast<int>(cores_.size());
    int coresAvailable = totalCores - coresUsed;
    int utilization = (totalCores > 0) ? (coresUsed * 100 / totalCores) : 0;

    outFile << "CPU utilization: " << utilization << "%\n";
    outFile << "Cores used: " << coresUsed << "\n";
    outFile << "Cores available: " << coresAvailable << "\n\n";

    outFile << "--------------------------------\n";
    outFile << "Running processes:\n";
    for (const auto& proc : allProcesses_) {
        if (proc->state.load() == ProcState::RUNNING) {
            outFile << std::left << std::setw(10) << proc->name
                     << " (" << proc->getStartTimestamp() << ")"
                     << "   Core: " << proc->coreId.load()
                     << "    " << proc->currentInstruction.load()
                     << " / " << proc->totalInstructions << "\n";
        }
    }

    outFile << "\nFinished processes:\n";
    for (const auto& proc : finished_) {
        outFile << std::left << std::setw(10) << proc->name
                 << " (" << proc->getStartTimestamp() << ")"
                 << "   Finished"
                 << "    " << proc->totalInstructions
                 << " / " << proc->totalInstructions << "\n";
    }
    outFile << "--------------------------------\n\n";

    outFile.close();
    std::cout << "Report generated at " << filepath << "!\n";
}