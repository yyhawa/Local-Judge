#include "problem_import.hpp"
#include "storage.hpp"
#include <zlib.h>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>

namespace {
constexpr size_t MiB=1024*1024, ArchiveLimit=128*MiB, InputLimit=64*MiB, AnswerLimit=16*MiB;

[[noreturn]] void badZip() { throw std::runtime_error("Invalid or unsupported ZIP archive"); }

class Zip {
    const std::string bytes;
    struct Entry { size_t start, compressed, size; unsigned method; uint32_t crc; };
    std::map<std::string,Entry> files;
    uint32_t number(size_t at,int count=4) const {
        if (at>bytes.size() || bytes.size()-at<(size_t)count) badZip();
        uint32_t result=0;
        for (int i=0;i<count;++i) result|=(uint32_t)(unsigned char)bytes[at+i]<<(8*i);
        return result;
    }
    static bool safeName(std::string_view name) {
        if (name.empty()) return false;
        while (!name.empty()) {
            const auto slash=name.find('/');
            const auto part=name.substr(0,slash);
            if (part.empty() || part=="." || part==".." || part.find_first_not_of(
                "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_.-")!=std::string_view::npos) return false;
            if (slash==std::string_view::npos) break;
            name.remove_prefix(slash+1);
        }
        return true;
    }
public:
    explicit Zip(std::string data):bytes(std::move(data)) {
        if (bytes.size()<22) badZip();
        size_t end=bytes.size()-22;
        const size_t first=end>65535 ? end-65535 : 0;
        while (number(end)!=0x06054b50 || end+22+number(end+20,2)!=bytes.size()) {
            if (end==first) badZip();
            --end;
        }
        const size_t count=number(end+10,2), directory=number(end+16), length=number(end+12);
        if (!count || count>1000 || number(end+4)!=0 || number(end+8,2)!=count ||
            directory>end || length!=end-directory) badZip();
        size_t pos=directory, expanded=0;
        std::set<std::string> names;
        for (size_t i=0;i<count;++i) {
            if (pos>end || end-pos<46 || number(pos)!=0x02014b50 || number(pos+34,2)!=0) badZip();
            const auto flags=number(pos+8,2), method=number(pos+10,2);
            const size_t compressed=number(pos+20), size=number(pos+24), local=number(pos+42);
            const size_t nameLength=number(pos+28,2), headerLength=46+nameLength+number(pos+30,2)+number(pos+32,2);
            if (headerLength>end-pos || (flags&~0x080eu) || (method!=0 && method!=8) ||
                (number(pos+38)>>16&0xf000)==0xa000 || local>directory || directory-local<30 ||
                number(local)!=0x04034b50 || number(local+6,2)!=flags || number(local+8,2)!=method ||
                number(local+26,2)!=nameLength) badZip();
            const auto name=bytes.substr(pos+46,nameLength);
            const size_t start=local+30+nameLength+number(local+28,2);
            if (!safeName(name) || !names.insert(name).second || start>directory || compressed>directory-start ||
                bytes.compare(local+30,nameLength,name)!=0 || size>ArchiveLimit-expanded ||
                (method==0 && compressed!=size)) badZip();
            if (name.back()=='/') {
                if (size!=0) badZip();
            } else files.emplace(name,Entry{start,compressed,size,method,number(pos+16)});
            expanded+=size;
            pos+=headerLength;
        }
        if (pos!=end) badZip();
    }
    std::string take(const std::string& name,size_t limit) {
        auto item=files.find(name);
        if (item==files.end()) throw std::runtime_error("Missing or repeated ZIP file: "+name);
        const auto entry=item->second;
        if (entry.size>limit) throw std::runtime_error("ZIP file exceeds the size limit: "+name);
        std::string data;
        if (!entry.method) data.assign(bytes.data()+entry.start,entry.size);
        else {
            data.resize(entry.size ? entry.size : 1);
            z_stream stream{};
            stream.next_in=(Bytef*)(bytes.data()+entry.start);
            stream.avail_in=(uInt)entry.compressed;
            stream.next_out=reinterpret_cast<Bytef*>(data.data());
            stream.avail_out=(uInt)data.size();
            if (inflateInit2(&stream,-MAX_WBITS)!=Z_OK) badZip();
            const int result=inflate(&stream,Z_FINISH);
            inflateEnd(&stream);
            if (result!=Z_STREAM_END || stream.total_in!=entry.compressed || stream.total_out!=entry.size) badZip();
            data.resize(entry.size);
        }
        if (crc32(0,reinterpret_cast<const Bytef*>(data.data()),(uInt)data.size())!=entry.crc)
            throw std::runtime_error("ZIP checksum mismatch: "+name);
        files.erase(item);
        return data;
    }
    bool empty() const { return files.empty(); }
};
}

bool isProblemFile(const std::filesystem::path& path) {
    const auto extension=path.extension();
    return _wcsicmp(extension.c_str(),L".json")==0 || _wcsicmp(extension.c_str(),L".zip")==0;
}

Problem readProblemFile(const std::filesystem::path& path) {
    if (!isProblemFile(path)) throw std::runtime_error("Choose a ZIP or JSON problem file");
    if (_wcsicmp(path.extension().c_str(),L".json")==0) return parseProblem(readFile(path,8*MiB));
    Zip archive(readFile(path,ArchiveLimit+MiB));
    const auto header=archive.take("problem.json",MiB);
    auto problem=parseProblemManifest(header,[&](const std::string& name,bool answer) {
        const std::string_view suffix=answer ? ".out" : ".in";
        if (name.size()<=suffix.size() || name.compare(name.size()-suffix.size(),suffix.size(),suffix)!=0)
            throw std::runtime_error("Invalid test file extension: "+name);
        auto data=archive.take(name,answer ? AnswerLimit : InputLimit);
        if (!data.empty() && (data.find('\0')!=std::string::npos ||
            !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data.data(),(int)data.size(),nullptr,0)))
            throw std::runtime_error("Test file must be UTF-8 without NUL: "+name);
        return data;
    });
    if (!archive.empty()) throw std::runtime_error("ZIP contains files not listed in problem.json");
    return problem;
}
