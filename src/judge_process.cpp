#include "judge_process.hpp"
#include "storage.hpp"
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <utility>

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h) : value(h) {}
    Handle(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value(std::exchange(other.value,nullptr)) {}
    ~Handle() { if (valid()) CloseHandle(value); }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};
static std::wstring quoteArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') { ++slashes; continue; }
        out.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += ch;
    }
    return out + std::wstring(slashes * 2, L'\\') + L"\"";
}
static std::vector<Handle> jobChildren(HANDLE job,DWORD rootPid) {
    std::vector<ULONG_PTR> storage(16);
    for (;;) {
        auto* list=reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(storage.data());
        if (QueryInformationJobObject(job,JobObjectBasicProcessIdList,list,(DWORD)(storage.size()*sizeof(ULONG_PTR)),nullptr)) {
            std::vector<Handle> children;
            for (DWORD i=0;i<list->NumberOfProcessIdsInList;++i) {
                auto pid=(DWORD)list->ProcessIdList[i];
                if (pid==rootPid) continue;
                Handle child(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid));
                if (!child.valid()) {
                    if (GetLastError()==ERROR_INVALID_PARAMETER) continue;
                    throw ProcessError("Cannot open a child process for cleanup");
                }
                BOOL inJob=FALSE;
                if (!IsProcessInJob(child.value,job,&inJob))
                    throw ProcessError("Cannot verify child process membership");
                if (inJob) children.push_back(std::move(child));
            }
            return children;
        }
        if (GetLastError()!=ERROR_MORE_DATA) throw ProcessError("Cannot list process job members");
        storage.resize(storage.size()*2);
    }
}
ProcessResult runProcess(const std::vector<std::wstring>& args, const fs::path& dir,
                                const std::string& input, ProcessBudget budget) {
    const auto inPath = dir / L"stdin.txt", outPath = dir / L"stdout.txt", errPath = dir / L"stderr.txt";
    writeFile(inPath, input);
    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle in(CreateFileW(inPath.c_str(), GENERIC_READ, FILE_SHARE_READ, &inheritable, OPEN_EXISTING, 0, nullptr));
    Handle out(CreateFileW(outPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable, CREATE_ALWAYS, 0, nullptr));
    Handle err(CreateFileW(errPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable, CREATE_ALWAYS, 0, nullptr));
    Handle notifications(CreateIoCompletionPort(INVALID_HANDLE_VALUE,nullptr,0,1));
    Handle job(CreateJobObjectW(nullptr, nullptr));
    if (!in.valid() || !out.valid() || !err.valid() || !job.valid() || !notifications.valid())
        throw ProcessError("Cannot prepare process resources");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY;
    limits.JobMemoryLimit=budget.memoryMiB*MiB;
    if (!SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        throw ProcessError("Cannot configure process job");
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT port{job.value,notifications.value};
    if (!SetInformationJobObject(job.value,JobObjectAssociateCompletionPortInformation,&port,sizeof(port)))
        throw ProcessError("Cannot monitor process job");
    auto accounting=[&] {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION stats{};
        if (!QueryInformationJobObject(job.value,JobObjectBasicAccountingInformation,&stats,sizeof(stats),nullptr))
            throw ProcessError("Cannot read process job accounting");
        return stats;
    };
    auto memoryExceeded=[&] {
        bool hit=false;
        DWORD event{};
        ULONG_PTR key{};
        LPOVERLAPPED processId{};
        // Bound the work done between resource checks when a job creates many processes.
        for (int i=0;i<256 && GetQueuedCompletionStatus(notifications.value,&event,&key,&processId,0);++i)
            hit|=event==JOB_OBJECT_MSG_JOB_MEMORY_LIMIT;
        return hit;
    };
    std::wstring command;
    for (const auto& arg : args) {
        if (!command.empty()) command += L' ';
        command += quoteArg(arg);
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = in.value;
    startup.hStdOutput = out.value;
    startup.hStdError = err.value;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(args.front().c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, dir.c_str(), &startup, &pi))
        throw ProcessError("Cannot start process (Windows error " + std::to_string(GetLastError()) + ")");
    Handle process(pi.hProcess), thread(pi.hThread);
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    if (!AssignProcessToJobObject(job.value, process.value) || ResumeThread(thread.value) == (DWORD)-1) {
        TerminateProcess(process.value, 1);
        WaitForSingleObject(process.value, 5000);
        throw ProcessError("Cannot start process in its job");
    }
    const auto deadline = start + std::chrono::milliseconds(budget.wallMs);
    auto oversized = [&] {
        LARGE_INTEGER a{}, b{};
        if (!GetFileSizeEx(out.value, &a) || !GetFileSizeEx(err.value, &b))
            throw ProcessError("Cannot inspect process output");
        return a.QuadPart + b.QuadPart > (long long)budget.outputBytes;
    };
    ProcessResult result;
    while (true) {
        auto remaining=std::chrono::ceil<std::chrono::milliseconds>(deadline-Clock::now()).count();
        DWORD state=WaitForSingleObject(process.value,(DWORD)(std::max)(0LL,(std::min)(10LL,remaining)));
        if (state!=WAIT_OBJECT_0 && state!=WAIT_TIMEOUT) throw ProcessError("Cannot wait for process");
        auto stats=accounting();
        result.cpu100ns=stats.TotalUserTime.QuadPart+stats.TotalKernelTime.QuadPart;
        PROCESS_MEMORY_COUNTERS memory{};
        if (K32GetProcessMemoryInfo(process.value,&memory,sizeof(memory)))
            result.peakWorkingSet=(std::max)(result.peakWorkingSet,(size_t)memory.PeakWorkingSetSize);
        if (memoryExceeded()) result.limit=ProcessLimit::Memory;
        else if (oversized()) result.limit=ProcessLimit::Output;
        else if (budget.cpuMs && result.cpu100ns>10000LL*budget.cpuMs) result.limit=ProcessLimit::Cpu;
        else if (state==WAIT_TIMEOUT && Clock::now()>=deadline) result.limit=ProcessLimit::Wall;
        if (result.limit!=ProcessLimit::None || state==WAIT_OBJECT_0) break;
    }
    result.wallMs=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();
    if (!GetExitCodeProcess(process.value,&result.code)) throw ProcessError("Cannot read process exit code");
    // Keep handles to the children: job membership can clear before their handles signal.
    auto children=jobChildren(job.value,pi.dwProcessId);
    if (!TerminateJobObject(job.value,1))
        throw ProcessError("Cannot terminate process job");
    const auto cleanupDeadline=Clock::now()+std::chrono::seconds(5);
    auto waitForExit=[&](HANDLE handle) {
        auto remaining=std::chrono::ceil<std::chrono::milliseconds>(cleanupDeadline-Clock::now()).count();
        if (WaitForSingleObject(handle,(DWORD)(std::max)(0LL,remaining))!=WAIT_OBJECT_0)
            throw ProcessError("Process did not terminate");
    };
    waitForExit(process.value);
    for (const auto& child:children) waitForExit(child.value);
    while (accounting().ActiveProcesses) {
        if (Clock::now()>=cleanupDeadline) throw ProcessError("Process job did not terminate");
        Sleep(5);
    }
    if (!QueryInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof(limits),nullptr))
        throw ProcessError("Cannot read process job peak memory");
    result.peakCommit=limits.PeakJobMemoryUsed;
    if (result.limit==ProcessLimit::None) {
        if (memoryExceeded()) result.limit=ProcessLimit::Memory;
        else if (oversized()) result.limit=ProcessLimit::Output;
    }
    result.err=readFile(errPath,budget.captureBytes,true);
    result.out=readFile(outPath,budget.captureBytes,true);
    return result;
}
