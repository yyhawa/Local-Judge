#include "judge.hpp"
#include "judge_process.hpp"
#include "problem.hpp"
#include "storage.hpp"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
struct CompilationError : std::runtime_error { using std::runtime_error::runtime_error; };
}

struct RunDirectory {
    fs::path path;
    explicit RunDirectory(const fs::path& parent) {
        fs::create_directories(parent);
        for (unsigned i = 0; i < 1000; ++i) {
            auto name = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(i);
            auto candidate = parent / name;
            if (fs::create_directory(candidate)) { path = std::move(candidate); return; }
        }
        throw std::runtime_error("Cannot allocate a run directory");
    }
    ~RunDirectory() { std::error_code error; fs::remove_all(path, error); }
};
std::wstring bundledTool(const Language& lang) {
    auto root=executableDirectory();
    auto relative=fs::path(L"toolchains")/lang.bundledPath;
    auto tool=root/relative;
    if (root.filename()==L"build" && !fs::is_regular_file(tool)) tool=root.parent_path()/relative;
    return tool.make_preferred().wstring();
}
std::wstring findTool(const std::wstring& tool) {
    if (!fs::path(tool).is_absolute()) throw ProcessError("Use an absolute tool path");
    if (!fs::is_regular_file(tool)) throw ProcessError("Tool not found: "+utf8(tool));
    return tool;
}
static constexpr ProcessBudget compileBudget{0,30000,1024,MiB};
static void checkCompilation(const ProcessResult& result,const std::string& label) {
    std::string message;
    if (result.limit==ProcessLimit::Wall) message=label+" timed out";
    else if (result.limit==ProcessLimit::Memory) message=label+" memory limit exceeded";
    else if (result.limit==ProcessLimit::Output) message=label+" output limit exceeded (1 MiB)";
    else if (!result.code) return;
    const auto& diagnostics=result.err.empty() ? result.out : result.err;
    if (!diagnostics.empty()) message+=(message.empty() ? "" : "\n\n")+diagnostics;
    if (message.empty()) message=label+" exited with code "+std::to_string(result.code);
    throw CompilationError(message);
}
static std::vector<std::wstring> compileProgram(const fs::path& dir, const std::wstring& tool,
                                                const std::string& source, bool cpp) {
    auto file = dir / (cpp ? L"main.cpp" : L"main.c");
    auto exe = dir / L"solution.exe";
    writeFile(file, source);
    auto result = runProcess({findTool(tool), cpp ? L"-std=c++17" : L"-std=c17",
                              L"-O2", L"-static", L"-Wl,--stack,8388608",
                              file.wstring(), L"-o", exe.wstring()},dir,"",compileBudget);
    checkCompilation(result,"Compiler");
    if (!fs::is_regular_file(exe)) throw ProcessError("Compiler produced no executable");
    return {exe.wstring()};
}
static std::vector<std::wstring> preparePython(const fs::path& dir, const std::wstring& tool,
                                               const std::string& source) {
    auto script = dir / L"main.py";
    writeFile(script, source);
    auto interpreter = findTool(tool);
    auto check = runProcess({interpreter,L"-I",L"-X",L"utf8",L"-m",L"py_compile",script.wstring()},dir,"",compileBudget);
    checkCompilation(check,"Python syntax check");
    return {interpreter,L"-I",L"-X",L"utf8",script.wstring()};
}
const Language languages[LanguageCount] = {
    {"cpp", L"C++", L"g++.exe", L"mingw64/bin/g++.exe", "#include <iostream>\n\nint main() {\n    return 0;\n}\n",
        [](const fs::path& dir, const std::wstring& tool, const std::string& source) { return compileProgram(dir, tool, source, true); }},
    {"c", L"C", L"gcc.exe", L"mingw64/bin/gcc.exe", "#include <stdio.h>\n\nint main(void) {\n    return 0;\n}\n",
        [](const fs::path& dir, const std::wstring& tool, const std::string& source) { return compileProgram(dir, tool, source, false); }},
    {"python", L"Python", L"python.exe", L"python/python.exe", "# Python\n", preparePython,100,64}
};
static std::string normalized(const std::string& text) {
    std::string result, line;
    for (size_t i = 0; i < text.size(); ++i) {
        char ch = text[i];
        if (ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        if (ch != '\n') { line += ch; continue; }
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
        result += line + '\n';
        line.clear();
    }
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
    result += line;
    while (!result.empty() && result.back() == '\n') result.pop_back();
    return result;
}
static constexpr std::string_view tokenWhitespace=" \t\n\r\v\f";
static std::string_view nextToken(std::string_view& text) {
    auto start=text.find_first_not_of(tokenWhitespace);
    if (start==std::string_view::npos) {
        text={};
        return {};
    }
    text.remove_prefix(start);
    auto length=(std::min)(text.find_first_of(tokenWhitespace),text.size());
    auto token=text.substr(0,length);
    text.remove_prefix(length);
    return token;
}
static std::string compareOutput(const std::string& actual,const std::string& expected,OutputChecker checker) {
    if (checker==OutputChecker::Lines) {
        auto output=normalized(actual);
        if (output==normalized(expected)) return "AC";
        return output.empty() ? "EO" : "WA";
    }
    std::string_view output=actual, answer=expected;
    auto got=nextToken(output), want=nextToken(answer);
    if (got.empty()) return want.empty() ? "AC" : "EO";
    while (got==want) {
        if (got.empty()) return "AC";
        got=nextToken(output);
        want=nextToken(answer);
    }
    return "WA";
}
const char* verdictText(const std::string& verdict) {
    if (verdict=="AC") return "Accepted";
    if (verdict=="WA") return "Wrong Answer";
    if (verdict=="TLE") return "Time Out";
    if (verdict=="RE") return "Runtime Error";
    if (verdict=="CE") return "Compilation Error";
    if (verdict=="OLE") return "Output Limit Exceeded";
    if (verdict=="MLE") return "Memory Limit Exceeded";
    if (verdict=="EO") return "Empty Output";
    if (verdict=="OK") return "Run Completed";
    if (verdict=="PENDING") return "Pending or Interrupted";
    return "Judge Error";
}
static std::string exitDetail(DWORD code) {
    char hex[11]{};
    std::snprintf(hex,sizeof(hex),"0x%08lX",(unsigned long)code);
    const char* description="Exit code";
    if (code==EXCEPTION_ACCESS_VIOLATION) description="Access violation";
    else if (code==EXCEPTION_STACK_OVERFLOW) description="Stack overflow";
    else if (code==EXCEPTION_INT_DIVIDE_BY_ZERO) description="Integer division by zero";
    else if (code==EXCEPTION_ILLEGAL_INSTRUCTION) description="Illegal instruction";
    return std::string(description)+" ("+hex+")\n";
}
Judgment judge(const fs::path& parent, const Language& language, const std::wstring& tool,
                      const std::string& source, const Problem& problem, Mode mode,
                      const std::string& input, const std::optional<std::string>& expected,
                      const std::function<std::optional<TestCase>(size_t)>& readCase) {
    RunDirectory work(parent);
    std::vector<std::wstring> command;
    try { command = language.prepare(work.path, tool, source); }
    catch (const CompilationError& e) { return {"CE", e.what()}; }
    catch (const std::exception& e) { return {"ERR",e.what()}; }
    std::vector<TestCase> customCases;
    if (mode == Mode::Custom) customCases.push_back({input, expected.value_or("")});
    const auto& cases = mode == Mode::Submit ? problem.tests : mode == Mode::Samples ? problem.samples : customCases;
    Judgment result{mode == Mode::Custom && !expected ? "OK" : "AC", ""};
    int cpuMs=problem.timeMs+language.cpuAllowanceMs;
    ProcessBudget budget{cpuMs,(std::max)(3*cpuMs,cpuMs+1000),
                         (size_t)(std::max)(problem.memoryMiB,language.minimumMemoryMiB)};
    for (size_t i=0;;++i) {
        std::optional<TestCase> loaded;
        if (readCase) {
            loaded=readCase(i);
            if (!loaded) {
                if (!i) return {"ERR","No test cases found"};
                break;
            }
        } else if (i>=cases.size()) break;
        const auto& test=readCase ? *loaded : cases[i];
        budget.outputBytes=test.output.size()>MiB ? test.output.size()+MiB : MiB;
        auto p = runProcess(command,work.path,test.input,budget);
        std::string verdict = "AC";
        if (p.limit==ProcessLimit::Cpu || p.limit==ProcessLimit::Wall) verdict = "TLE";
        else if (p.limit==ProcessLimit::Memory) verdict = "MLE";
        else if (p.limit==ProcessLimit::Output) verdict = "OLE";
        else if (p.code) verdict = "RE";
        else if (mode == Mode::Custom && !expected) verdict = "OK";
        else {
            verdict=compareOutput(readFile(work.path/L"stdout.txt",budget.outputBytes),test.output,problem.checker);
        }
        if (result.verdict == "AC" && verdict != "AC") result.verdict = verdict;
        if (mode == Mode::Custom) result.verdict = verdict;
        result.detail += "#"+std::to_string(i+1)+"  "+verdictText(verdict)+"  CPU "+
                         std::to_string(p.cpu100ns/10000)+" ms  Wall "+std::to_string(p.wallMs)+" ms  Peak job commit "+
                         std::to_string((p.peakCommit+1023)/1024)+" KiB\n";
        if (p.peakWorkingSet)
            result.detail+="Peak process working set: "+std::to_string((p.peakWorkingSet+1023)/1024)+" KiB\n";
        if (p.limit==ProcessLimit::Cpu) result.detail+="CPU limit: "+std::to_string(budget.cpuMs)+" ms\n";
        else if (p.limit==ProcessLimit::Wall) result.detail+="Wall limit: "+std::to_string(budget.wallMs)+" ms\n";
        else if (p.limit==ProcessLimit::Memory) result.detail+="Job memory limit: "+std::to_string(budget.memoryMiB)+" MiB\n";
        if (verdict=="RE") result.detail+=exitDetail(p.code);
        if (mode != Mode::Submit) {
            result.detail += "stdout:\n" + p.out + "\n";
            if (!p.err.empty()) result.detail += "stderr:\n" + p.err + "\n";
            if (verdict == "WA" || verdict == "EO") result.detail += "expected:\n" + test.output.substr(0, 16000) + "\n";
        }
    }
    return result;
}
