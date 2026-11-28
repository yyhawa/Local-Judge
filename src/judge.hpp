#pragma once
#include "problem.hpp"
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>


struct Language {
    const char* id;
    const wchar_t* label;
    const wchar_t* defaultTool;
    const wchar_t* bundledPath;
    const char* starter;
    using Prepare = std::vector<std::wstring> (*)(const std::filesystem::path&, const std::wstring&, const std::string&);
    Prepare prepare;
    int cpuAllowanceMs=0;
    int minimumMemoryMiB=0;
};

inline constexpr std::size_t LanguageCount=3;
extern const Language languages[LanguageCount];

std::wstring bundledTool(const Language& lang);
std::wstring findTool(const std::wstring& tool);
const char* verdictText(const std::string& verdict);

enum class Mode { Custom, Samples, Submit };
struct Judgment { std::string verdict, detail; };
Judgment judge(const std::filesystem::path& parent, const Language& language, const std::wstring& tool,
                      const std::string& source, const Problem& problem, Mode mode,
                      const std::string& input, const std::optional<std::string>& expected,
                      const std::function<std::optional<TestCase>(size_t)>& readCase={});
