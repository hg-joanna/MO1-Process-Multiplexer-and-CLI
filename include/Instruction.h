#pragma once
#include <string>

enum class OpCode { PRINT, DECLARE, ADD, SUBTRACT, SLEEP, FOR, ENDFOR, UNKNOWN };

// A single bytecode-like instruction belonging to a process's generated
// program. Most opcodes carry their operands in arg1/arg2/arg3 as plain
// text (each operand may be a literal uint16 value or a variable name -
// Process::getValue figures out which at execution time).
//
// FOR/ENDFOR are loop-control instructions. Rather than re-parsing program
// text at runtime to find matching loop boundaries, the program generator
// wires up jumpTarget directly when it builds a process's instruction list,
// so the interpreter can just jump.
class Instruction {
public:
    Instruction() = default;

    // Builds a simple instruction from a human-readable line, e.g.:
    //   "DECLARE x 10"
    //   "ADD result x 5"
    //   "SUBTRACT result result 1"
    //   "PRINT \"Hello\""
    //   "PRINT \"Value from: \" + x"
    //   "SLEEP 3"
    // Intended for simple, non-control-flow instructions. FOR/ENDFOR loops
    // are constructed directly (see Scheduler::generateProgram) since they
    // need jump targets a single line of text can't express on its own.
    explicit Instruction(const std::string& rawLine);

    OpCode op = OpCode::UNKNOWN;
    std::string arg1;
    std::string arg2;
    std::string arg3;

    // PRINT only: when true, the printed message is arg1 followed by the
    // current value of variable arg2, matching PRINT("..." + x).
    bool printConcat = false;

    // FOR only: number of times to repeat the loop body.
    int repeatCount = 0;

    // FOR: index of the instruction to run right after the loop is done
    // (i.e. one past the matching ENDFOR).
    // ENDFOR: index of the matching FOR instruction, to jump back to so the
    // loop condition can be re-checked.
    int jumpTarget = -1;
};