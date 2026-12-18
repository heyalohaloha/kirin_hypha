// Windows ends a native test that throws without a catch (0xc0000409) or faults (SegFault)
// with only an exit code, so CI showed no reason for days (12-18). Linked into Windows test
// executables only: print the exception text, or the fault code and the call stack, then
// end the process the same way as before so ctest still reports the failure.
#if defined (_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#include <cstdlib>
#include <exception>

#pragma comment (lib, "dbghelp.lib")

namespace
{
LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;

void printFrame (HANDLE process, DWORD64 address)
{
    alignas (SYMBOL_INFO) char storage[sizeof (SYMBOL_INFO) + 256] {};
    auto* symbol = reinterpret_cast<SYMBOL_INFO*> (storage);
    symbol->SizeOfStruct = sizeof (SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    DWORD64 symbolOffset = 0;
    IMAGEHLP_LINE64 line {};
    line.SizeOfStruct = sizeof (line);
    DWORD lineOffset = 0;
    const bool named = SymFromAddr (process, address, &symbolOffset, symbol) != FALSE;
    const bool placed = SymGetLineFromAddr64 (process, address, &lineOffset, &line) != FALSE;
    std::fprintf (stderr, "  at %p %s+0x%llx %s:%lu\n", reinterpret_cast<void*> (address),
                  named ? symbol->Name : "?", static_cast<unsigned long long> (symbolOffset),
                  placed ? line.FileName : "?", placed ? line.LineNumber : 0ul);
}

void printStack (const CONTEXT& faultContext)
{
    const HANDLE process = GetCurrentProcess();
    SymSetOptions (SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize (process, nullptr, TRUE);
    CONTEXT context = faultContext;
    STACKFRAME64 frame {};
    frame.AddrPC.Offset = context.Rip;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrStack.Offset = context.Rsp;
    frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
    for (int depth = 0; depth < 48; ++depth)
    {
        if (StackWalk64 (IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame, &context, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr) == FALSE
            || frame.AddrPC.Offset == 0)
            break;
        printFrame (process, frame.AddrPC.Offset);
    }
    std::fflush (stderr);
}

LONG WINAPI onFault (EXCEPTION_POINTERS* info)
{
    std::fflush (stdout);
    std::fprintf (stderr, "native test fault 0x%08lx at %p (thread %lu)\n",
                  static_cast<unsigned long> (info->ExceptionRecord->ExceptionCode),
                  info->ExceptionRecord->ExceptionAddress, GetCurrentThreadId());
    printStack (*info->ContextRecord);
    // The runtime's own filter turns an uncaught C++ exception into std::terminate.
    return previousFilter != nullptr ? previousFilter (info) : EXCEPTION_CONTINUE_SEARCH;
}

void onTerminate()
{
    std::fflush (stdout);
    if (const auto current = std::current_exception())
    {
        try { std::rethrow_exception (current); }
        catch (const std::exception& error) { std::fprintf (stderr, "uncaught exception: %s\n", error.what()); }
        catch (...) { std::fprintf (stderr, "uncaught exception of a non-standard type\n"); }
    }
    else
    {
        std::fprintf (stderr, "std::terminate without an active exception\n");
    }
    CONTEXT context {};
    RtlCaptureContext (&context);
    printStack (context);
    std::abort();
}

const bool installed = []
{
    std::set_terminate (onTerminate);
    previousFilter = SetUnhandledExceptionFilter (onFault);
    return true;
}();
} // namespace
#endif
