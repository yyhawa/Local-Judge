#include "problem.hpp"
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include <stdexcept>

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0);
    if (!n) throw std::runtime_error("Invalid UTF-8");
    std::wstring out(n, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), out.data(), n);
    return out;
}
std::string utf8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (!n) throw std::runtime_error("Invalid UTF-16");
    std::string out(n, 0);
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}
std::wstring display(const std::string& s) {
    try { return wide(s); }
    catch (const std::exception&) {
        int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
        std::wstring out(n, 0);
        if (n) MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), out.data(), n);
        return out;
    }
}
namespace {
struct Json {
    enum Kind { String, Number, Decimal, Object, Array } kind;
    std::string str;
    int number = 0;
    std::map<std::string, Json> fields;
    std::vector<Json> items;
    explicit Json(Kind type) : kind(type) {}
    const Json& get(const std::string& key, Kind type) const {
        auto it = fields.find(key);
        if (kind != Object || it == fields.end() || it->second.kind != type)
            throw std::runtime_error("Missing or invalid field: " + key);
        return it->second;
    }
};
class JsonParser {
    const std::string& source;
    size_t pos = 0;
    [[noreturn]] void fail() const {
        throw std::runtime_error("Invalid JSON at byte " + std::to_string(pos + 1));
    }
    void space() { while (pos < source.size() && std::string(" \t\r\n").find(source[pos]) != std::string::npos) ++pos; }
    bool eat(char ch) {
        space();
        if (pos == source.size() || source[pos] != ch) return false;
        ++pos;
        return true;
    }
    unsigned hex() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos == source.size()) fail();
            char ch = source[pos++];
            unsigned digit = ch >= '0' && ch <= '9' ? ch - '0' :
                             ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 :
                             ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : 16;
            if (digit == 16) fail();
            value = value * 16 + digit;
        }
        return value;
    }
    std::string string() {
        if (!eat('"')) fail();
        std::string out;
        while (pos < source.size()) {
            unsigned char ch = source[pos++];
            if (ch == '"') return out;
            if (ch < 32) fail();
            if (ch != '\\') { out += (char)ch; continue; }
            if (pos == source.size()) fail();
            ch = source[pos++];
            switch (ch) {
                case '"': case '/': case '\\': out += (char)ch; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned first = hex();
                    if (!first) fail();
                    std::wstring chars(1, (wchar_t)first);
                    if (first >= 0xd800 && first <= 0xdbff) {
                        if (source.compare(pos, 2, "\\u") != 0) fail();
                        pos += 2;
                        unsigned second = hex();
                        if (second < 0xdc00 || second > 0xdfff) fail();
                        chars += (wchar_t)second;
                    }
                    out += utf8(chars);
                    break;
                }
                default: fail();
            }
        }
        fail();
    }
    Json value(int depth) {
        if (depth > 20) fail();
        if (eat('{')) {
            Json j(Json::Object);
            if (eat('}')) return j;
            do {
                auto key = string();
                if (!eat(':')) fail();
                if (!j.fields.emplace(key, value(depth + 1)).second) fail();
            } while (eat(','));
            if (!eat('}')) fail();
            return j;
        }
        if (eat('[')) {
            Json j(Json::Array);
            if (eat(']')) return j;
            do { j.items.push_back(value(depth + 1)); } while (eat(','));
            if (!eat(']')) fail();
            return j;
        }
        space();
        if (pos == source.size()) fail();
        if (source[pos] == '"') {
            Json j(Json::String);
            j.str = string();
            return j;
        }
        auto begin = pos;
        while (pos < source.size() && source[pos] >= '0' && source[pos] <= '9') ++pos;
        if (pos == begin || pos - begin > 9 || (pos - begin > 1 && source[begin] == '0')) fail();
        if (pos<source.size() && source[pos]=='.') {
            auto fraction=++pos;
            while (pos<source.size() && source[pos]>='0' && source[pos]<='9') ++pos;
            if (pos==fraction) fail();
            Json j(Json::Decimal);
            j.str=source.substr(begin,pos-begin);
            return j;
        }
        Json j(Json::Number);
        j.number = std::stoi(source.substr(begin, pos - begin));
        return j;
    }
public:
    explicit JsonParser(const std::string& text) : source(text) {}
    Json parse() {
        wide(source);
        if (source.compare(0, 3, "\xef\xbb\xbf") == 0) pos = 3;
        auto j = value(0);
        space();
        if (pos != source.size()) fail();
        return j;
    }
};
} // namespace

static Problem parseDocument(const std::string& data,int version,bool withCases,
                             const std::function<std::string(const std::string&,bool)>& readCaseFile={}) {
    auto root = JsonParser(data).parse();
    if (root.get("version", Json::Number).number != version)
        throw std::runtime_error("version must be "+std::to_string(version));
    const auto& score=root.get("difficulty",Json::Decimal).str;
    if (score.compare(0,2,"0.")!=0 || score.size()>4)
        throw std::runtime_error("difficulty must be a decimal from 0.01 to 0.99 in steps of 0.01");
    int difficulty=(score[2]-'0')*10+(score.size()==4 ? score[3]-'0' : 0);
    if (!difficulty) throw std::runtime_error("difficulty must be at least 0.01");
    if (root.fields.size()!=(withCases ? 9u : 7u)+root.fields.count("memoryLimitMiB")+root.fields.count("checker"))
        throw std::runtime_error("Unrecognized problem field");
    Problem p{root.get("title", Json::String).str, root.get("description", Json::String).str,
              root.get("input", Json::String).str, root.get("output", Json::String).str,
              root.get("timeLimitMs", Json::Number).number, difficulty, {}, {}};
    if (p.title.find_first_not_of(" \t\r\n") == std::string::npos ||
        p.title.find_first_of("\r\n") != std::string::npos || wide(p.title).size() > 120)
        throw std::runtime_error("title must be a single non-empty line (max 120 UTF-16 units)");
    if (p.timeMs < 50 || p.timeMs > 30000) throw std::runtime_error("timeLimitMs must be 50 to 30000");
    if (root.fields.count("memoryLimitMiB")) {
        p.memoryMiB=root.get("memoryLimitMiB",Json::Number).number;
        if (p.memoryMiB<16 || p.memoryMiB>2048) throw std::runtime_error("memoryLimitMiB must be 16 to 2048");
    }
    if (root.fields.count("checker")) {
        const auto& name=root.get("checker",Json::String).str;
        if (name=="tokens") p.checker=OutputChecker::Tokens;
        else if (name!="lines") throw std::runtime_error("checker must be lines or tokens");
    }
    if (!withCases) return p;
    auto cases = [&](const char* key, std::vector<TestCase>& target) {
        const auto& items = root.get(key, Json::Array).items;
        if (items.empty() || items.size() > 200) throw std::runtime_error(std::string(key) + " must contain 1 to 200 cases");
        for (const auto& item : items) {
            try {
                auto test=TestCase{item.get("input", Json::String).str, item.get("output", Json::String).str};
                if (item.fields.size()!=2) throw std::runtime_error("Expected only input and output");
                if (readCaseFile) test={readCaseFile(test.input,false),readCaseFile(test.output,true)};
                target.push_back(std::move(test));
            }
            catch (const std::exception& e) {
                throw std::runtime_error(std::string(key) + "[" + std::to_string(target.size()) + "]: " + e.what());
            }
        }
    };
    cases("samples", p.samples);
    cases("tests", p.tests);
    return p;
}

Problem parseProblem(const std::string& data) { return parseDocument(data,1,true); }
Problem parseProblemManifest(const std::string& data,
                             const std::function<std::string(const std::string&,bool)>& readCaseFile) {
    return parseDocument(data,2,true,readCaseFile);
}
Problem parseProblemHeader(const std::string& data) { return parseDocument(data,2,false); }

std::string problemHeader(const Problem& problem) {
    auto quote=[](const std::string& value) {
        std::string result="\"";
        constexpr char Hex[]="0123456789abcdef";
        for (unsigned char c:value) {
            if (c=='"' || c=='\\') result+='\\';
            if (c<32) {
                result+="\\u00";
                result+=Hex[c>>4];
                result+=Hex[c&15];
            } else result+=static_cast<char>(c);
        }
        return result+'"';
    };
    return "{\"version\":2,\"title\":"+quote(problem.title)+",\"description\":"+quote(problem.description)+
           ",\"input\":"+quote(problem.input)+",\"output\":"+quote(problem.output)+
           ",\"timeLimitMs\":"+std::to_string(problem.timeMs)+",\"difficulty\":0."+
           (problem.difficulty<10 ? "0" : "")+std::to_string(problem.difficulty)+
           ",\"memoryLimitMiB\":"+std::to_string(problem.memoryMiB)+",\"checker\":\""+
           (problem.checker==OutputChecker::Tokens ? "tokens" : "lines")+"\"}";
}
