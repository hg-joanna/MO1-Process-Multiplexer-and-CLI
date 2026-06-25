#include "Process1.h"

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

#include "Utils.h"

Process::Process(std::string name_, int id_, int totalInstructions_)
    : name(std::move(name_)), id(id_), totalInstructions(totalInstructions_) {}

std::string Process::getStartTimestamp() const {
    std::lock_guard<std::mutex> lk(metaMutex_);
    return startTimestamp_;
}

void Process::setStartTimestamp(const std::string& ts) {
    std::lock_guard<std::mutex> lk(metaMutex_);
    startTimestamp_ = ts;
}

void Process::beginDispatch(const std::string& outputDir) {
    bool isFirstEver = !headerWritten_;
    std::ios_base::openmode mode = isFirstEver ? (std::ios::out | std::ios::trunc)
                                                : (std::ios::out | std::ios::app);

    // Opening a file can transiently fail right after its parent directory
    // was created (e.g. antivirus/indexer briefly locking newly created
    // files on Windows). Retry a few times before giving up - the process
    // still runs and logs in-memory either way.
    const int kMaxAttempts = 5;
    for (int attempt = 1; attempt <= kMaxAttempts; ++attempt) {
        outFile_.open(outputDir + "/" + name + ".txt", mode);
        if (outFile_.is_open()) break;
        outFile_.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(10 * attempt));
    }

    if (outFile_.is_open()) {
        if (isFirstEver) {
            headerWritten_ = true;
            setStartTimestamp(utils::getCurrentTimestamp());
            outFile_ << "Process name: " << name << "\n";
            outFile_ << "Logs:\n\n";
        }
    } else {
        std::cerr << "Warning: Could not open log file for " << name
                   << "; continuing without a file log for this dispatch.\n";
    }
}

void Process::endDispatch() {
    if (outFile_.is_open()) outFile_.close();
}

// Returns the literal value of a token if it parses as a non-negative
// integer, otherwise treats it as a variable name. Variables seen for the
// first time are auto-declared at 0, per the instruction set spec. Either
// way the result is clamped to the uint16 range [0, 65535].
int Process::getValue(const std::string& token) {
    if (token.empty()) return 0;

    bool isNumber = !token.empty();
    for (char c : token) {
        if (!std::isdigit(static_cast<unsigned char>(c))) { isNumber = false; break; }
    }

    if (isNumber) {
        long v = std::atol(token.c_str());
        if (v < 0) v = 0;
        if (v > 65535) v = 65535;
        return static_cast<int>(v);
    }

    auto it = memoryScratchpad_.find(token);
    if (it == memoryScratchpad_.end()) {
        memoryScratchpad_[token] = 0;
        return 0;
    }
    return it->second;
}

void Process::setValue(const std::string& varName, long rawValue) {
    if (rawValue < 0) rawValue = 0;
    if (rawValue > 65535) rawValue = 65535;
    memoryScratchpad_[varName] = static_cast<int>(rawValue);
}

StepResult Process::stepTick(int coreId_, uint64_t currentTick, int delayPerExec) {
    coreId.store(coreId_);

    // Burn one tick of the configured inter-instruction delay before the
    // next instruction is allowed to execute.
    if (delayCounter_ > 0) {
        delayCounter_--;
        return StepResult::CONTINUE;
    }

    if (programCounter_ >= static_cast<int>(instructions.size())) {
        state.store(ProcState::FINISHED);
        return StepResult::FINISHED;
    }

    const Instruction& instr = instructions[programCounter_];

    switch (instr.op) {
        case OpCode::PRINT: {
            std::string message = instr.arg1;
            if (instr.printConcat) {
                message += std::to_string(getValue(instr.arg2));
            }
            std::string logLine = "(" + utils::getCurrentTimestamp() + ") Core:" +
                                   std::to_string(coreId_) + " \"" + message + "\"";
            if (outFile_.is_open()) {
                outFile_ << logLine << "\n";
                outFile_.flush();
            }
            {
                std::lock_guard<std::mutex> lk(logMutex);
                executedLogs.push_back(logLine);
            }
            programCounter_++;
            break;
        }
        case OpCode::DECLARE: {
            int v = instr.arg2.empty() ? 0 : std::atoi(instr.arg2.c_str());
            setValue(instr.arg1, v);
            programCounter_++;
            break;
        }
        case OpCode::ADD: {
            long result = static_cast<long>(getValue(instr.arg2)) + static_cast<long>(getValue(instr.arg3));
            setValue(instr.arg1, result);
            programCounter_++;
            break;
        }
        case OpCode::SUBTRACT: {
            long result = static_cast<long>(getValue(instr.arg2)) - static_cast<long>(getValue(instr.arg3));
            setValue(instr.arg1, result);
            programCounter_++;
            break;
        }
        case OpCode::SLEEP: {
            int cycles = instr.arg1.empty() ? 0 : std::atoi(instr.arg1.c_str());
            programCounter_++;
            currentInstruction.store(programCounter_);
            if (cycles > 0) {
                wakeAtTick.store(currentTick + static_cast<uint64_t>(cycles));
                return StepResult::SLEEPING;
            }
            break;
        }
        case OpCode::FOR: {
            if (instr.repeatCount > 0) {
                loopStack_.push_back({programCounter_, instr.repeatCount});
                programCounter_++;
            } else {
                // Zero repeats: skip straight past the loop body.
                programCounter_ = (instr.jumpTarget >= 0) ? instr.jumpTarget : programCounter_ + 1;
            }
            break;
        }
        case OpCode::ENDFOR: {
            if (!loopStack_.empty()) {
                loopStack_.back().remaining--;
                if (loopStack_.back().remaining > 0) {
                    programCounter_ = loopStack_.back().forIndex + 1;
                } else {
                    loopStack_.pop_back();
                    programCounter_++;
                }
            } else {
                programCounter_++;
            }
            break;
        }
        default:
            programCounter_++;
            break;
    }

    currentInstruction.store(programCounter_);

    if (programCounter_ >= static_cast<int>(instructions.size()) && loopStack_.empty()) {
        state.store(ProcState::FINISHED);
        return StepResult::FINISHED;
    }

    delayCounter_ = delayPerExec;
    return StepResult::CONTINUE;
}

void Process::printSmi() const {
    std::lock_guard<std::mutex> lk(logMutex);
    std::cout << "\nProcess name: " << name << "\n";
    std::cout << "ID: " << id << "\n";
    std::cout << "Logs:\n";
    for (const auto& log : executedLogs) {
        std::cout << log << "\n";
    }
    std::cout << "\n";

    if (state.load() == ProcState::FINISHED) {
        std::cout << "Finished!\n";
    } else {
        std::cout << "Current instruction line: " << currentInstruction.load() << "\n";
        std::cout << "Lines of code: " << totalInstructions << "\n";
    }
    std::cout << "\n";
}