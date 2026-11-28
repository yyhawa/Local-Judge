#include "storage.hpp"
#include "problem.hpp"
#include <algorithm>
#include <fstream>

std::string readFile(const fs::path& path, size_t limit, bool truncate) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open file");
    std::string data;
    char buffer[16384];
    while (data.size() < limit && in) {
        const auto count=std::min(sizeof(buffer),limit-data.size());
        in.read(buffer,static_cast<std::streamsize>(count));
        data.append(buffer,static_cast<size_t>(in.gcount()));
    }
    if (!truncate && data.size()==limit && in.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("File exceeds the size limit");
    if (in.bad()) throw std::runtime_error("Cannot read file");
    return data;
}
void writeFile(const fs::path& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary);
    out.write(data.data(), (std::streamsize)data.size());
    out.close();
    if (!out) throw std::runtime_error("Cannot write file");
}
fs::path executableDirectory() {
    wchar_t executable[32768];
    DWORD length=GetModuleFileNameW(nullptr,executable,32768);
    if (!length || length>=32768) throw std::runtime_error("Cannot locate Local Judge");
    return fs::path(executable).parent_path();
}
fs::path appData() {
    wchar_t path[32768];
    DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", path, 32768);
    if (!size || size >= 32768) throw std::runtime_error("LOCALAPPDATA is unavailable");
    auto dir = fs::path(path) / L"LocalJudge";
    if (fs::is_regular_file(executableDirectory()/L"LocalJudge.installation.ini"))
        dir/=L"Installed";
    fs::create_directories(dir);
    return dir;
}
template<class T> T Database::api(const char* name) {
    auto address = GetProcAddress(lib, name);
    if (!address) throw std::runtime_error("Windows SQLite API unavailable");
    return reinterpret_cast<T>(reinterpret_cast<void*>(address));
}

int Database::collect(void* rows, int count, char** data, char**) noexcept {
    try {
        Row row;
        for (int i = 0; i < count; ++i) row.emplace_back(data[i] ? data[i] : "");
        static_cast<Rows*>(rows)->push_back(std::move(row));
        return 0;
    } catch (...) { return 1; }
}

Database::Database(const fs::path& path,bool readOnly) {
    const bool newDatabase=!readOnly && !fs::exists(path);
    lib = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) throw std::runtime_error("Windows SQLite is unavailable");
    try {
        close = api<Close>("sqlite3_close");
        exec = api<Exec>("sqlite3_exec");
        error = api<Error>("sqlite3_errmsg");
        const auto name=utf8(path.wstring());
        using OpenV2=int (*)(const char*,sqlite3**,int,const char*);
        const int opened=readOnly ? api<OpenV2>("sqlite3_open_v2")(name.c_str(),&db,1,nullptr) :
                                    api<Open>("sqlite3_open")(name.c_str(),&db);
        if (opened!=0)
            throw std::runtime_error(db ? error(db) : "Cannot open database");
        sql("PRAGMA busy_timeout=3000");
        if (readOnly) return;
        sql("PRAGMA foreign_keys=ON;"
            "CREATE TABLE IF NOT EXISTS collections(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE);"
            "CREATE TABLE IF NOT EXISTS problems(id INTEGER PRIMARY KEY AUTOINCREMENT, collection INTEGER NOT NULL REFERENCES collections(id) ON DELETE CASCADE,"
            "title TEXT NOT NULL, document TEXT NOT NULL, difficulty INTEGER CHECK(difficulty BETWEEN 1 AND 99),"
            "starred INTEGER NOT NULL DEFAULT 0 CHECK(starred IN (0,1)));"
            "CREATE TABLE IF NOT EXISTS drafts(problem INTEGER REFERENCES problems(id) ON DELETE CASCADE, language TEXT, code TEXT, PRIMARY KEY(problem,language));"
            "CREATE TABLE IF NOT EXISTS submissions(id INTEGER PRIMARY KEY, problem INTEGER, title TEXT, language TEXT, source TEXT,"
            "created TEXT NOT NULL DEFAULT (datetime('now','localtime')), verdict TEXT NOT NULL);"
            "CREATE INDEX IF NOT EXISTS submissions_problem_verdict ON submissions(problem,verdict);"
            "CREATE TABLE IF NOT EXISTS code_versions(id INTEGER PRIMARY KEY, problem INTEGER NOT NULL REFERENCES problems(id) ON DELETE CASCADE,"
            "language TEXT NOT NULL, name TEXT NOT NULL, code TEXT NOT NULL);"
            "CREATE INDEX IF NOT EXISTS code_versions_problem ON code_versions(problem,id);"
            "CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT);");
        sql("BEGIN IMMEDIATE");
        bool hasDifficulty=false, hasStarred=false, hasNote=false, hasDeleted=false, hasDeletedDate=false, hasNotebook=false, hasNotebookCode=false;
        for (const auto& column:sql("PRAGMA table_info(problems)")) {
            if (column[1]=="difficulty") hasDifficulty=true;
            if (column[1]=="starred") hasStarred=true;
            if (column[1]=="note") hasNote=true;
            if (column[1]=="deleted") hasDeleted=true;
            if (column[1]=="deleted_date") hasDeletedDate=true;
            if (column[1]=="notebook") hasNotebook=true;
            if (column[1]=="notebook_code") hasNotebookCode=true;
        }
        if (!hasDifficulty) sql("ALTER TABLE problems ADD COLUMN difficulty INTEGER CHECK(difficulty BETWEEN 1 AND 99)");
        if (!hasStarred) sql("ALTER TABLE problems ADD COLUMN starred INTEGER NOT NULL DEFAULT 0 CHECK(starred IN (0,1))");
        if (!hasNote) sql("ALTER TABLE problems ADD COLUMN note TEXT NOT NULL DEFAULT ''");
        if (!hasDeleted) sql("ALTER TABLE problems ADD COLUMN deleted INTEGER NOT NULL DEFAULT 0");
        if (!hasDeletedDate) sql("ALTER TABLE problems ADD COLUMN deleted_date TEXT NOT NULL DEFAULT ''");
        if (!hasNotebook) sql("ALTER TABLE problems ADD COLUMN notebook TEXT NOT NULL DEFAULT ''");
        if (!hasNotebookCode) sql("ALTER TABLE problems ADD COLUMN notebook_code TEXT NOT NULL DEFAULT ''");
        bool hasHidden=false;
        for (const auto& column:sql("PRAGMA table_info(collections)"))
            if (column[1]=="hidden") hasHidden=true;
        if (!hasHidden) sql("ALTER TABLE collections ADD COLUMN hidden INTEGER NOT NULL DEFAULT 0");
        const auto seed=executableDirectory()/L"demo-library.sql";
        const auto installation=seed.parent_path()/L"LocalJudge.installation.ini";
        if (newDatabase && fs::is_regular_file(installation))
            sql("INSERT INTO settings(key,value) VALUES('ui_language','en')");
        if (newDatabase && fs::is_regular_file(seed) &&
            GetPrivateProfileIntW(L"LocalJudge",L"SeedExample",0,installation.c_str())==1 &&
            sql("SELECT 1 FROM collections LIMIT 1").empty())
            sql(readFile(seed,32*1024*1024));
        sql("CREATE TABLE IF NOT EXISTS problem_cases("
            "problem INTEGER NOT NULL REFERENCES problems(id) ON DELETE CASCADE,"
            "sample INTEGER NOT NULL CHECK(sample IN (0,1)), ordinal INTEGER NOT NULL,"
            "input TEXT NOT NULL, output TEXT NOT NULL, PRIMARY KEY(problem,sample,ordinal))");
        auto pending=sql("SELECT id FROM problems p WHERE difficulty IS NOT NULL AND "
                         "NOT EXISTS(SELECT 1 FROM problem_cases c WHERE c.problem=p.id)");
        for (const auto& row:pending) {
            const auto& id=row.front();
            const auto document=sql("SELECT document FROM problems WHERE id="+id);
            std::optional<Problem> problem;
            try { problem=parseProblem(document.front().front()); }
            catch (const std::runtime_error&) { continue; }
            storeCases(id,*problem);
            sql("UPDATE problems SET document="+literal(problemHeader(*problem))+" WHERE id="+id);
        }
        sql("CREATE TRIGGER IF NOT EXISTS delete_problem_submissions AFTER DELETE ON problems "
            "BEGIN DELETE FROM submissions WHERE problem=OLD.id; END;");
        sql("COMMIT");
    } catch (...) {
        if (db) close(db);
        FreeLibrary(lib);
        throw;
    }
}

Database::~Database() { close(db); FreeLibrary(lib); }

Database::Rows Database::sql(const std::string& query) {
    Rows result;
    if (exec(db, query.c_str(), collect, &result, nullptr) != 0) throw std::runtime_error(error(db));
    return result;
}

struct sqlite3_stmt;
void Database::storeCases(const std::string& id,const Problem& problem) {
    using Prepare=int (*)(sqlite3*,const char*,int,sqlite3_stmt**,const char**);
    using StatementCall=int (*)(sqlite3_stmt*);
    using BindInt=int (*)(sqlite3_stmt*,int,int);
    using BindText=int (*)(sqlite3_stmt*,int,const char*,int,void (*)(void*));
    const auto prepare=api<Prepare>("sqlite3_prepare_v2");
    const auto step=api<StatementCall>("sqlite3_step");
    const auto reset=api<StatementCall>("sqlite3_reset");
    const auto bindInt=api<BindInt>("sqlite3_bind_int");
    const auto bindText=api<BindText>("sqlite3_bind_text");
    struct Statement {
        StatementCall finalize;
        sqlite3_stmt* value=nullptr;
        ~Statement() { if (value) finalize(value); }
    } statement{api<StatementCall>("sqlite3_finalize")};
    const auto query="INSERT INTO problem_cases(problem,sample,ordinal,input,output) VALUES("+literal(id)+",?,?,?,?)";
    if (prepare(db,query.c_str(),-1,&statement.value,nullptr)!=0) throw std::runtime_error(error(db));
    auto write=[&](const std::vector<TestCase>& cases,bool sample) {
        auto stmt=statement.value;
        for (size_t i=0;i<cases.size();++i) {
            const auto& item=cases[i];
            if (bindInt(stmt,1,sample)!=0 || bindInt(stmt,2,(int)i)!=0 ||
                bindText(stmt,3,item.input.c_str(),(int)item.input.size(),nullptr)!=0 ||
                bindText(stmt,4,item.output.c_str(),(int)item.output.size(),nullptr)!=0 ||
                step(stmt)!=101 || reset(stmt)!=0)
                throw std::runtime_error(error(db));
        }
    };
    write(problem.samples,true);
    write(problem.tests,false);
}

std::optional<TestCase> Database::readCase(const std::string& id,bool sample,size_t index) {
    auto rows=sql("SELECT input,output FROM problem_cases WHERE problem="+literal(id)+
                  " AND sample="+std::to_string(sample)+" AND ordinal="+std::to_string(index));
    if (rows.empty()) return {};
    return TestCase{std::move(rows[0][0]),std::move(rows[0][1])};
}

std::vector<TestCase> Database::samplePreviews(const std::string& id) {
    auto rows=sql("SELECT substr(input,1,2000),substr(output,1,2000),substr(input,2001,1)!='',substr(output,2001,1)!='' "
                  "FROM problem_cases WHERE problem="+literal(id)+" AND sample=1 ORDER BY ordinal");
    std::vector<TestCase> previews;
    previews.reserve(rows.size());
    for (auto& row:rows) {
        for (int i=0;i<2;++i) if (row[i+2]=="1") row[i]+="\n…";
        previews.push_back({std::move(row[0]),std::move(row[1])});
    }
    return previews;
}

std::string literal(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\0') throw std::runtime_error("Unexpected NUL in text");
        if (c == '\'') out += '\'';
        out += c;
    }
    return out + "'";
}
