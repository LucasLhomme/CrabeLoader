/*
** CrabeLoader
** File description:
** Unit tests for CrashReporter classification, UEF chaining, caught SEH faults and report quota.
** Exercises the real Win32 CrashReporter and CrashHandler inside a temporary directory.
** Never launches the game; synthetic EXCEPTION_POINTERS test the UEF without killing the process.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/diagnostics/crash_reporter.hpp"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

using crabe::infrastructure::CrashHandler;
using crabe::infrastructure::CrashReporter;
using crabe::infrastructure::FilterDecision;
using crabe::infrastructure::classifyException;
using crabe::infrastructure::exceptionName;
using crabe::infrastructure::isAcceptableSymbolDisplacement;
using crabe::infrastructure::isPrecededByCallInstruction;
using crabe::infrastructure::kMaxSymbolDisplacement;

namespace fs = std::filesystem;

int g_checks = 0;
int g_previousFilterCalls = 0;
DWORD g_lastForwardedCode = 0;

void require(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

LONG WINAPI sentinelUnhandledFilter(EXCEPTION_POINTERS* pointers) noexcept
{
    ++g_previousFilterCalls;
    if (pointers && pointers->ExceptionRecord)
        g_lastForwardedCode = pointers->ExceptionRecord->ExceptionCode;
    return EXCEPTION_CONTINUE_SEARCH;
}

std::vector<fs::path> listFiles(const fs::path& dir, const std::string& suffix)
{
    std::vector<fs::path> result;
    if (!fs::exists(dir))
        return result;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (!entry.is_regular_file())
            continue;
        const std::string name = entry.path().filename().string();
        if (name.size() >= suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            result.push_back(entry.path());
        }
    }
    return result;
}

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

int raiseAndSwallow(DWORD code)
{
    __try {
        RaiseException(code, 0, 0, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
    return 0;
}

EXCEPTION_POINTERS makeSyntheticPointers(EXCEPTION_RECORD& record, CONTEXT& context,
                                         DWORD code, std::uintptr_t address) noexcept
{
    std::memset(&record, 0, sizeof(record));
    std::memset(&context, 0, sizeof(context));
    RtlCaptureContext(&context);
    record.ExceptionCode = code;
    record.ExceptionAddress = reinterpret_cast<void*>(address);
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        record.NumberParameters = 2;
        record.ExceptionInformation[0] = 0;
        record.ExceptionInformation[1] = 0xDEADBEEFu;
    }
    EXCEPTION_POINTERS pointers{};
    pointers.ExceptionRecord = &record;
    pointers.ContextRecord = &context;
    return pointers;
}

void testClassifyException()
{
    // Below fault severity floor: informational / notification codes.
    require(classifyException(0x00000000u, false) == FilterDecision::PassThrough,
            "code 0x00000000 passes through");
    require(classifyException(0x40010006u, false) == FilterDecision::PassThrough,
            "DBG_PRINTEXCEPTION_C passes through");
    require(classifyException(0x406D1388u, false) == FilterDecision::PassThrough,
            "MS_VC_EXCEPTION passes through");
    require(classifyException(0x7FFFFFFFu, true) == FilterDecision::PassThrough,
            "code below 0x80000000 passes through");

    // Breakpoint and single-step are filtered regardless of debugger presence.
    require(classifyException(EXCEPTION_BREAKPOINT, false) == FilterDecision::PassThrough,
            "EXCEPTION_BREAKPOINT passes through without debugger");
    require(classifyException(EXCEPTION_BREAKPOINT, true) == FilterDecision::PassThrough,
            "EXCEPTION_BREAKPOINT passes through with debugger");
    require(classifyException(EXCEPTION_SINGLE_STEP, false) == FilterDecision::PassThrough,
            "EXCEPTION_SINGLE_STEP passes through without debugger");
    require(classifyException(EXCEPTION_SINGLE_STEP, true) == FilterDecision::PassThrough,
            "EXCEPTION_SINGLE_STEP passes through with debugger");

    // C++ and CLR exceptions.
    require(classifyException(0xE06D7363u, false) == FilterDecision::PassThrough,
            "MSVC C++ exception passes through");
    require(classifyException(0xE0434352u, false) == FilterDecision::PassThrough,
            "CLR exception passes through");

    // Benign COM/RPC first-chance codes.
    require(classifyException(0x80010100u, false) == FilterDecision::PassThrough,
            "RPC_E_SYS_CALL_FAILED (0x80010100) passes through");
    require(classifyException(0x80010108u, false) == FilterDecision::PassThrough,
            "RPC_E_DISCONNECTED (0x80010108) passes through");
    require(classifyException(0x8001010Eu, false) == FilterDecision::PassThrough,
            "RPC_E_WRONG_THREAD (0x8001010E) passes through");
    require(classifyException(0x80010001u, false) == FilterDecision::PassThrough,
            "RPC_E_CALL_REJECTED (0x80010001) passes through");

    // Fatal exceptions must be reported.
    require(classifyException(EXCEPTION_ACCESS_VIOLATION, false) == FilterDecision::Report,
            "EXCEPTION_ACCESS_VIOLATION is reported");
    require(classifyException(EXCEPTION_ILLEGAL_INSTRUCTION, false) == FilterDecision::Report,
            "EXCEPTION_ILLEGAL_INSTRUCTION is reported");
    require(classifyException(EXCEPTION_INT_DIVIDE_BY_ZERO, false) == FilterDecision::Report,
            "EXCEPTION_INT_DIVIDE_BY_ZERO is reported");
    require(classifyException(EXCEPTION_STACK_OVERFLOW, false) == FilterDecision::Report,
            "EXCEPTION_STACK_OVERFLOW is reported");
    require(classifyException(EXCEPTION_DATATYPE_MISALIGNMENT, false) == FilterDecision::Report,
            "EXCEPTION_DATATYPE_MISALIGNMENT is reported");
    require(classifyException(0xC0000409u, false) == FilterDecision::Report,
            "STATUS_STACK_BUFFER_OVERRUN is reported");
    require(classifyException(0xC0000374u, false) == FilterDecision::Report,
            "STATUS_HEAP_CORRUPTION is reported");
    require(classifyException(0xC0000602u, false) == FilterDecision::Report,
            "STATUS_FAIL_FAST_EXCEPTION is reported");
}

void testExceptionNames()
{
    require(std::strcmp(exceptionName(EXCEPTION_ACCESS_VIOLATION),
                        "EXCEPTION_ACCESS_VIOLATION") == 0,
            "access violation name");
    require(std::strcmp(exceptionName(EXCEPTION_STACK_OVERFLOW),
                        "EXCEPTION_STACK_OVERFLOW") == 0,
            "stack overflow name");
    require(std::strcmp(exceptionName(EXCEPTION_BREAKPOINT), "EXCEPTION_BREAKPOINT") == 0,
            "breakpoint name");
    require(std::strcmp(exceptionName(EXCEPTION_SINGLE_STEP), "EXCEPTION_SINGLE_STEP") == 0,
            "single step name");
    require(std::strcmp(exceptionName(0x80010100u), "RPC_E_SYS_CALL_FAILED") == 0,
            "0x80010100 name");
    require(std::strcmp(exceptionName(0x80010108u), "RPC_E_DISCONNECTED") == 0,
            "0x80010108 name");
    require(std::strcmp(exceptionName(0x12345678u), "UNKNOWN") == 0,
            "unknown code name");
}

void testSymbolDisplacementCap()
{
    require(kMaxSymbolDisplacement == 0x10000u, "kMaxSymbolDisplacement is 0x10000");
    require(isAcceptableSymbolDisplacement(0u), "displacement 0 is accepted");
    require(isAcceptableSymbolDisplacement(0x42u), "small displacement is accepted");
    require(isAcceptableSymbolDisplacement(0x10000u), "displacement 0x10000 is accepted");
    require(!isAcceptableSymbolDisplacement(0x10001u), "displacement 0x10001 is rejected");
    require(!isAcceptableSymbolDisplacement(0xDD44BBu), "large bogus displacement is rejected");
}

void testCallSiteDetection()
{
    // Near relative call: E8 rel32 (5 bytes).
    const std::uint8_t nearCall[] = { 0x90, 0x90, 0xE8, 0x11, 0x22, 0x33, 0x44 };
    require(isPrecededByCallInstruction(nearCall, sizeof(nearCall)), "E8 rel32 detected (7B buffer)");
    require(isPrecededByCallInstruction(nearCall + 2, 5), "E8 rel32 detected (5B buffer)");
    require(!isPrecededByCallInstruction(nearCall + 3, 4), "E8 rel32 rejected when truncated");

    // Indirect call register: FF D0 (call eax, 2 bytes).
    const std::uint8_t callReg[] = { 0xFF, 0xD0 };
    require(isPrecededByCallInstruction(callReg, sizeof(callReg)), "FF D0 (call eax) detected");

    // Indirect call [reg]: FF 10 (call [eax], 2 bytes).
    const std::uint8_t callDeref[] = { 0xFF, 0x10 };
    require(isPrecededByCallInstruction(callDeref, sizeof(callDeref)), "FF 10 (call [eax]) detected");

    // Indirect call [reg+disp8]: FF 55 08 (call [ebp+8], 3 bytes).
    const std::uint8_t callDisp8[] = { 0xFF, 0x55, 0x08 };
    require(isPrecededByCallInstruction(callDisp8, sizeof(callDisp8)), "FF 55 08 (call [ebp+8]) detected");

    // Indirect call [SIB]: FF 14 24 (call [esp], 3 bytes).
    const std::uint8_t callSib[] = { 0xFF, 0x14, 0x24 };
    require(isPrecededByCallInstruction(callSib, sizeof(callSib)), "FF 14 24 (call [esp]) detected");

    // Indirect call [SIB+disp8]: FF 54 24 04 (call [esp+4], 4 bytes).
    const std::uint8_t callSibDisp8[] = { 0xFF, 0x54, 0x24, 0x04 };
    require(isPrecededByCallInstruction(callSibDisp8, sizeof(callSibDisp8)), "FF 54 24 04 detected");

    // Indirect call [disp32]: FF 15 xx xx xx xx (IAT call, 6 bytes).
    const std::uint8_t callIat[] = { 0xFF, 0x15, 0x10, 0x20, 0x40, 0x00 };
    require(isPrecededByCallInstruction(callIat, sizeof(callIat)), "FF 15 disp32 (IAT call) detected");

    // Indirect call [reg+disp32]: FF 90 xx xx xx xx (vtable call, 6 bytes).
    const std::uint8_t callVtable[] = { 0xFF, 0x90, 0x80, 0x00, 0x00, 0x00 };
    require(isPrecededByCallInstruction(callVtable, sizeof(callVtable)), "FF 90 disp32 (vtable call) detected");

    // Indirect call [SIB+disp32]: FF 94 24 xx xx xx xx (7 bytes).
    const std::uint8_t callSibDisp32[] = { 0xFF, 0x94, 0x24, 0x00, 0x01, 0x00, 0x00 };
    require(isPrecededByCallInstruction(callSibDisp32, sizeof(callSibDisp32)), "FF 94 sib disp32 detected");

    // Non-call instructions must be rejected.
    const std::uint8_t jmpReg[] = { 0xFF, 0xE0 }; // jmp eax (reg == 4)
    require(!isPrecededByCallInstruction(jmpReg, sizeof(jmpReg)), "FF E0 (jmp eax) rejected");
    const std::uint8_t pushMem[] = { 0xFF, 0x35, 0x10, 0x20, 0x40, 0x00 }; // push [disp32] (reg == 6)
    require(!isPrecededByCallInstruction(pushMem, sizeof(pushMem)), "FF 35 (push [disp32]) rejected");
    const std::uint8_t nops[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    require(!isPrecededByCallInstruction(nops, sizeof(nops)), "NOP sequence rejected");
    require(!isPrecededByCallInstruction(nullptr, 5), "null buffer rejected");
    require(!isPrecededByCallInstruction(callReg, 0), "zero length rejected");
}

void testThreadSlotCapacity()
{
    require(CrashReporter::kMaxThreadSlots == 64, "CrashReporter::kMaxThreadSlots is 64");

    // Keep all 64 threads alive simultaneously so Windows cannot recycle thread IDs.
    std::atomic<std::size_t> ready{0};
    std::atomic<std::size_t> claimed{0};
    std::atomic<bool> release{false};
    std::vector<std::thread> workers;
    workers.reserve(CrashReporter::kMaxThreadSlots);

    for (std::size_t i = 0; i < CrashReporter::kMaxThreadSlots; ++i) {
        workers.emplace_back([&ready, &claimed, &release, i]() {
            const std::string label = "slot-" + std::to_string(i);
            CrashReporter::setActiveHook(label);
            char out[CrashReporter::kLabelCapacity]{};
            CrashReporter::currentHook(out, sizeof(out));
            if (label == out)
                claimed.fetch_add(1, std::memory_order_relaxed);
            ready.fetch_add(1, std::memory_order_release);
            while (!release.load(std::memory_order_acquire))
                Sleep(1);
        });
    }

    while (ready.load(std::memory_order_acquire) < CrashReporter::kMaxThreadSlots)
        Sleep(1);

    // A 65th distinct live thread must fail gracefully without crashing or overwriting slots.
    bool overflowEmpty = false;
    std::thread overflowThread([&overflowEmpty]() {
        CrashReporter::setActiveHook("slot-overflow");
        char out[CrashReporter::kLabelCapacity]{};
        CrashReporter::currentHook(out, sizeof(out));
        overflowEmpty = (out[0] == '\0');
    });
    overflowThread.join();

    release.store(true, std::memory_order_release);
    for (std::thread& worker : workers)
        worker.join();

    require(claimed.load(std::memory_order_relaxed) == CrashReporter::kMaxThreadSlots,
            "all 64 distinct thread slots can be claimed and read back");
    require(overflowEmpty, "thread beyond kMaxThreadSlots degrades gracefully");
}

void testCaughtExceptionsAndQuota(const fs::path& tempDir)
{
    const LPTOP_LEVEL_EXCEPTION_FILTER originalFilter =
        SetUnhandledExceptionFilter(&sentinelUnhandledFilter);

    require(CrashReporter::install(tempDir.string().c_str()),
            "CrashReporter::install succeeds");
    CrashReporter::pushBreadcrumb("test: installed crash reporter");

    const LPTOP_LEVEL_EXCEPTION_FILTER installedFilter = SetUnhandledExceptionFilter(nullptr);
    SetUnhandledExceptionFilter(installedFilter);
    require(installedFilter != nullptr && installedFilter != &sentinelUnhandledFilter,
            "CrashReporter installs its own unhandled exception filter");

    // Caught hardware faults inside CrashHandler::runGuarded must never write reports
    // or consume kMaxReports.
    for (int i = 0; i < 5; ++i) {
        const bool ok = CrashHandler::runGuarded(
            []() { RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr); },
            "test::guardedFault");
        require(!ok, "CrashHandler::runGuarded returns false on caught SEH fault");
    }

    // Caught noise exceptions must also leave report count untouched.
    require(raiseAndSwallow(EXCEPTION_BREAKPOINT) == 1, "caught breakpoint swallowed");
    require(raiseAndSwallow(EXCEPTION_SINGLE_STEP) == 1, "caught single-step swallowed");
    require(raiseAndSwallow(0x80010100u) == 1, "caught 0x80010100 swallowed");
    require(raiseAndSwallow(0x80010108u) == 1, "caught 0x80010108 swallowed");

    require(CrashReporter::reportsWritten() == 0,
            "caught SEH and noise exceptions write zero crash reports");
    require(listFiles(tempDir, ".txt").empty(),
            "no crash-*.txt written for caught exceptions");
    require(listFiles(tempDir, ".dmp").empty(),
            "no crash-*.dmp written for caught exceptions");

    // Caught EXCEPTION_STACK_OVERFLOW may produce a lightweight VEH stack-overflow file,
    // but must NOT consume the UEF kMaxReports quota.
    require(raiseAndSwallow(EXCEPTION_STACK_OVERFLOW) == 1,
            "caught stack overflow swallowed");
    require(CrashReporter::reportsWritten() == 0,
            "VEH stack overflow report does not consume UEF kMaxReports quota");
    const auto soFiles = listFiles(tempDir, "-stackoverflow.txt");
    require(soFiles.size() == 1, "minimal VEH writes one stackoverflow report");
    const std::string soText = readFile(soFiles[0]);
    require(soText.find("EXCEPTION_STACK_OVERFLOW") != std::string::npos,
            "stackoverflow report names EXCEPTION_STACK_OVERFLOW");
    require(soText.find("vectored handler (stack overflow)") != std::string::npos,
            "stackoverflow report identifies minimal VEH source");
    // Repeated stack overflow must not emit a second file.
    require(raiseAndSwallow(EXCEPTION_STACK_OVERFLOW) == 1,
            "second caught stack overflow swallowed");
    require(listFiles(tempDir, "-stackoverflow.txt").size() == 1,
            "minimal VEH stack overflow report fires at most once");

    // Noise codes reaching UEF must still pass through to the previous filter without writing.
    EXCEPTION_RECORD record{};
    CONTEXT context{};
    const DWORD noiseCodes[] = {
        EXCEPTION_BREAKPOINT,
        EXCEPTION_SINGLE_STEP,
        0xE06D7363u,
        0xE0434352u,
        0x80010100u,
        0x80010108u,
    };
    g_previousFilterCalls = 0;
    for (DWORD code : noiseCodes) {
        EXCEPTION_POINTERS pointers = makeSyntheticPointers(record, context, code, 0x00401000u);
        (void)installedFilter(&pointers);
    }
    require(g_previousFilterCalls == 6,
            "UEF chains every filtered noise exception to the previous filter");
    require(CrashReporter::reportsWritten() == 0,
            "filtered noise codes in UEF write zero reports");

    // Deduplication: same code + address + thread reports once.
    {
        EXCEPTION_POINTERS pointers =
            makeSyntheticPointers(record, context, EXCEPTION_ACCESS_VIOLATION, 0x00402001u);
        (void)installedFilter(&pointers);
        (void)installedFilter(&pointers);
        require(CrashReporter::reportsWritten() == 1,
                "duplicate fault on same address/thread writes only one report");
    }

    // Remaining quota: faults at distinct addresses stop strictly at kMaxReports (3).
    const std::uintptr_t extraAddresses[] = {
        0x00402002u,
        0x00402003u,
        0x00402004u,
        0x00402005u,
    };
    for (std::uintptr_t address : extraAddresses) {
        EXCEPTION_POINTERS pointers =
            makeSyntheticPointers(record, context, EXCEPTION_ACCESS_VIOLATION, address);
        (void)installedFilter(&pointers);
    }
    require(CrashReporter::reportsWritten() == CrashReporter::kMaxReports,
            "UEF stops writing at CrashReporter::kMaxReports (3)");

    const std::string lastReport = readFile(CrashReporter::lastReportPath());
    require(lastReport.find("unhandled exception filter") != std::string::npos,
            "UEF report identifies unhandled exception filter source");
    require(lastReport.find("EXCEPTION_ACCESS_VIOLATION") != std::string::npos,
            "UEF report names EXCEPTION_ACCESS_VIOLATION");
    require(lastReport.find("test: installed crash reporter") != std::string::npos,
            "UEF report preserves breadcrumbs");

    const auto dmpFiles = listFiles(tempDir, ".dmp");
    require(dmpFiles.size() == CrashReporter::kMaxReports,
            "exactly kMaxReports minidump files generated");

    // Verify total non-SO .txt reports == kMaxReports.
    std::size_t uefTxtCount = 0;
    for (const auto& path : listFiles(tempDir, ".txt")) {
        if (path.filename().string().find("-stackoverflow.txt") == std::string::npos)
            ++uefTxtCount;
    }
    require(uefTxtCount == CrashReporter::kMaxReports,
            "exactly kMaxReports text crash reports generated");

    // Verify previous filter was chained even after quota was exhausted.
    require(g_previousFilterCalls == 6 + 2 + 4,
            "UEF always chains to previous filter even after quota exhaustion");
    require(g_lastForwardedCode == EXCEPTION_ACCESS_VIOLATION,
            "previous filter saw the last forwarded exception code");

    CrashReporter::uninstall();
    const LPTOP_LEVEL_EXCEPTION_FILTER restored = SetUnhandledExceptionFilter(originalFilter);
    require(restored == &sentinelUnhandledFilter,
            "CrashReporter::uninstall restores previous unhandled exception filter");
}

} // namespace

int main()
{
    const fs::path tempDir =
        fs::temp_directory_path() / ("crabeloader_crash_test_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(tempDir, ec);

    testClassifyException();
    testExceptionNames();
    testSymbolDisplacementCap();
    testCallSiteDetection();
    testThreadSlotCapacity();
    testCaughtExceptionsAndQuota(tempDir);

    fs::remove_all(tempDir, ec);

    std::cout << "[PASSED] test_crash_reporter (" << g_checks << " checks)" << std::endl;
    return 0;
}
