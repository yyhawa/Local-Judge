#pragma once
#include <functional>
#include <string>
#include <vector>

std::wstring wide(const std::string& text);
std::string utf8(const std::wstring& text);
std::wstring display(const std::string& text);

struct TestCase { std::string input, output; };
enum class OutputChecker { Lines, Tokens };
struct Problem {
    std::string title, description, input, output;
    int timeMs, difficulty;
    std::vector<TestCase> samples, tests;
    int memoryMiB=256;
    OutputChecker checker=OutputChecker::Lines;
};
Problem parseProblem(const std::string& data);
Problem parseProblemManifest(const std::string& data,
                             const std::function<std::string(const std::string&,bool)>& readCaseFile);
Problem parseProblemHeader(const std::string& data);
std::string problemHeader(const Problem& problem);
