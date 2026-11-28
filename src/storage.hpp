#pragma once
#include "problem.hpp"
#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

std::string readFile(const fs::path& path, size_t limit, bool truncate = false);
void writeFile(const fs::path& path, const std::string& data);
fs::path executableDirectory();
fs::path appData();

struct sqlite3;
class Database {
    using Row = std::vector<std::string>;
    using Rows = std::vector<Row>;
    HMODULE lib = nullptr;
    sqlite3* db = nullptr;
    using Open = int (*)(const char*, sqlite3**);
    using Close = int (*)(sqlite3*);
    using Exec = int (*)(sqlite3*, const char*, int (*)(void*, int, char**, char**), void*, char**);
    using Error = const char* (*)(sqlite3*);
    Close close = nullptr;
    Exec exec = nullptr;
    Error error = nullptr;
    template<class T> T api(const char* name);
    static int collect(void* rows, int count, char** data, char**) noexcept;
public:
    explicit Database(const fs::path& path,bool readOnly=false);
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    ~Database();
    Rows sql(const std::string& query);
    void storeCases(const std::string& id,const Problem& problem);
    std::optional<TestCase> readCase(const std::string& id,bool sample,size_t index);
    std::vector<TestCase> samplePreviews(const std::string& id);
};
std::string literal(const std::string& s);
