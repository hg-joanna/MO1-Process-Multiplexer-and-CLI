// process.h - a single schedulable process and its instruction interpreter state.
#pragma once

#include <atomic>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "Instruction.h"

enum class ProcState { READY, RUNNING, WAITING, FINISHED };

// Result of advancing a process by exactly one CPU tick. The scheduler uses
// this to decide whether the process keeps the core for another tick, gets
// preempted (round-robin quantum expiry), goes to sleep, or has finished.
enum class StepResult { CONTINUE, SLEEPING, FINISHED };

class Process {
public:
    Process(std::string name, int id, int totalInstructions);

    // Advances this process by exactly one CPU tick: either burns one tick
    // of the configured inter-instruction delay, or executes the next
    // instruction (which may itself start a SLEEP, enter/exit a loop, or
    // finish the program). The caller (Scheduler) is responsible for having
    // called beginDispatch()/endDispatch() around the sequence of stepTick
    // calls for one dispatch slice. coreId is whichever core is currently
    // running this process; currentTick is the scheduler's global CPU tick
    // counter, used to time SLEEP wake-ups.
    StepResult stepTick(int coreId, uint64_t currentTick, int delayPerExec);

    // Opens this process's log file for the duration of one dispatch slice
    // (called by the scheduler right before stepTick calls begin) and closes
    // it again the instant the process leaves the core (called right after
    // the last stepTick of that slice, whether it finished, slept, or got
    // preempted). This keeps the number of simultaneously open file handles
    // bounded by num-cpu instead of by however many processes have ever
    // existed - holding one file open per process for its entire lifetime
    // (including all the time it spends queued/sleeping behind other
    // processes) can exhaust the OS's per-process open-file-handle limit
    // once a few hundred processes have been created.
    void beginDispatch(const std::string& outputDir);
    void endDispatch();

    void printSmi() const;

    // Thread-safe accessor/setter for the timestamp this process first
    // started running. Empty until the process has been dispatched once.
    std::string getStartTimestamp() const;
    void setStartTimestamp(const std::string& ts);

    const std::string name;
    const int id;
    const int totalInstructions;

    // Safe to read from any thread without locking.
    std::atomic<int> currentInstruction{0}; // program counter / "current instruction line"
    std::atomic<int> coreId{-1};
    std::atomic<ProcState> state{ProcState::READY};
    std::atomic<uint64_t> wakeAtTick{0};    // valid only while state == WAITING

    std::vector<Instruction> instructions;

    mutable std::mutex logMutex;
    std::vector<std::string> executedLogs;

private:
    int getValue(const std::string& token);             // literal uint16 OR variable (auto-declares at 0)
    void setValue(const std::string& varName, long rawValue); // clamps to [0, 65535]

    struct LoopFrame {
        int forIndex;   // index of the FOR instruction itself
        int remaining;  // iterations left, including the one in progress
    };
    std::vector<LoopFrame> loopStack_;

    int programCounter_ = 0;
    int delayCounter_ = 0; // ticks left to wait before the next instruction may run

    std::unordered_map<std::string, int> memoryScratchpad_;

    std::ofstream outFile_;   // only open while actually dispatched on a core
    bool headerWritten_ = false;

    mutable std::mutex metaMutex_; // guards startTimestamp_ (not atomic-safe)
    std::string startTimestamp_;
};