#include "Instruction.h"
#include "Utils.h"
#include <cstdlib>
#include <sstream>

Instruction::Instruction(const std::string& rawLine) {
    std::string cleanLine = utils::trim(rawLine);
    if (cleanLine.empty()) return;

    std::stringstream ss(cleanLine);
    std::string command;
    ss >> command;

    if (command == "PRINT") {
        op = OpCode::PRINT;
        std::string rest;
        std::getline(ss, rest);
        rest = utils::trim(rest);

        // Look for the optional "<literal>" + varName concatenation form.
        size_t plusPos = std::string::npos;
        if (!rest.empty() && rest.front() == '"') {
            size_t closeQuote = rest.find('"', 1);
            if (closeQuote != std::string::npos) {
                plusPos = rest.find('+', closeQuote);
            }
        }

        if (plusPos != std::string::npos) {
            std::string literalPart = utils::trim(rest.substr(0, plusPos));
            std::string varPart = utils::trim(rest.substr(plusPos + 1));
            if (!literalPart.empty() && literalPart.front() == '"') literalPart.erase(0, 1);
            if (!literalPart.empty() && literalPart.back() == '"') literalPart.pop_back();
            arg1 = literalPart;
            arg2 = varPart;
            printConcat = true;
        } else {
            std::string literalPart = rest;
            if (!literalPart.empty() && literalPart.front() == '"') literalPart.erase(0, 1);
            if (!literalPart.empty() && literalPart.back() == '"') literalPart.pop_back();
            arg1 = literalPart;
        }
    } else if (command == "DECLARE") {
        op = OpCode::DECLARE;
        ss >> arg1;                       // variable name
        if (!(ss >> arg2)) arg2 = "0";    // optional initial value, defaults to 0
    } else if (command == "ADD") {
        op = OpCode::ADD;
        ss >> arg1 >> arg2 >> arg3;       // dest, operandA (var/literal), operandB (var/literal)
    } else if (command == "SUBTRACT") {
        op = OpCode::SUBTRACT;
        ss >> arg1 >> arg2 >> arg3;
    } else if (command == "SLEEP") {
        op = OpCode::SLEEP;
        ss >> arg1;                       // number of CPU ticks to sleep
    } else if (command == "FOR") {
        op = OpCode::FOR;
        ss >> arg1;                       // loop repeat count (jumpTarget wired up by generator)
        repeatCount = arg1.empty() ? 0 : std::atoi(arg1.c_str());
    } else if (command == "ENDFOR") {
        op = OpCode::ENDFOR;
    }
}