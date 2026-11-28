#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>

inline constexpr size_t MiB=1024*1024;
struct ProcessError : std::runtime_error { using std::runtime_error::runtime_error; };
enum class ProcessLimit { None, Cpu, Wall, Memory, Output };
struct ProcessBudget {
    int cpuMs, wallMs;
    size_t memoryMiB;
    size_t captureBytes=16000;
    size_t outputBytes=MiB;
};
struct ProcessResult {
    DWORD code=0;
    ProcessLimit limit=ProcessLimit::None;
    long long wallMs=0, cpu100ns=0;
    size_t peakCommit=0, peakWorkingSet=0;
    std::string out, err;
};
ProcessResult runProcess(const std::vector<std::wstring>& args, const std::filesystem::path& dir,
                                const std::string& input, ProcessBudget budget);
