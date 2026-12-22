// Crash reports on Windows: the unhandled-exception filter, and abort. The stack
// is module offsets, which llvm-symbolizer reads against the build's own exe.
#include "crash_handler.h"

#include <windows.h>

#include <array>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <span>

namespace kf {
namespace {
constexpr std::size_t path_capacity = 1024;
constexpr ULONG backtrace_depth = 62;
constexpr ULONG overflow_stack_bytes = 1 << 16; // kept back, so a stack overflow can be reported
std::array<char, path_capacity> report_directory{};

// A file of the report, or stderr. Writes what it can: there is nobody to tell.
void write_text(HANDLE out, const char *text) {
    DWORD wrote = 0;
    if (out != INVALID_HANDLE_VALUE && out != nullptr)
        WriteFile(out, text, static_cast<DWORD>(std::strlen(text)), &wrote, nullptr);
}

void write_frame(HANDLE out, const void *address) {
    HMODULE module = nullptr;
    std::array<char, MAX_PATH> path{};
    std::array<char, MAX_PATH + 48> line{};
    const auto at = reinterpret_cast<std::uintptr_t>(address);
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<const char *>(address), &module) &&
        GetModuleFileNameA(module, path.data(), static_cast<DWORD>(path.size() - 1)) != 0) {
        const char *slash = std::strrchr(path.data(), '\\');
        std::snprintf(line.data(), line.size(), "%s+0x%llx\n", slash ? slash + 1 : path.data(),
                      static_cast<unsigned long long>(at - reinterpret_cast<std::uintptr_t>(module)));
    } else {
        std::snprintf(line.data(), line.size(), "0x%llx\n", static_cast<unsigned long long>(at));
    }
    write_text(out, line.data());
}

using Frames = std::span<void *const>;

// The return addresses from where the fault was, without the handler's own
// frames. RtlCaptureStackBackTrace stops at a faulting function that has no
// unwind data, which is any that uses no stack.
std::size_t unwind(CONTEXT context, std::span<void *> frames) {
    // The registers hold addresses as numbers.
    // NOLINTBEGIN(performance-no-int-to-ptr)
    std::size_t count = 0;
    while (count < frames.size() && context.Rip != 0) {
        frames[count++] = reinterpret_cast<void *>(context.Rip);
        DWORD64 image = 0;
        if (RUNTIME_FUNCTION *function = RtlLookupFunctionEntry(context.Rip, &image, nullptr)) {
            void *handler_data = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context, &handler_data, &establisher,
                             nullptr);
        } else if (count == 1) { // only the innermost can be such a function
            context.Rip = *reinterpret_cast<const DWORD64 *>(context.Rsp);
            context.Rsp += sizeof(DWORD64);
        } else {
            break;
        }
    }
    // NOLINTEND(performance-no-int-to-ptr)
    return count;
}

void write_report(const char *cause, Frames frames) {
    std::array<char, path_capacity + 48> path{};
    std::snprintf(path.data(), path.size(), "%scrash-%lld.txt", report_directory.data(),
                  static_cast<long long>(std::time(nullptr)));
    HANDLE file = CreateFileA(path.data(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE error_output = GetStdHandle(STD_ERROR_HANDLE);
    for (HANDLE out : {file, error_output}) {
        write_text(out, cause);
        write_text(out, crash_state_ready());
        write_text(out, "backtrace:\n");
        for (const void *frame : frames)
            write_frame(out, frame);
    }
    if (file == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(file);
    write_text(error_output, "kf2: crash report written to ");
    write_text(error_output, path.data());
    write_text(error_output, "\n");
}

LONG WINAPI on_exception(EXCEPTION_POINTERS *exception) {
    const EXCEPTION_RECORD &record = *exception->ExceptionRecord;
    std::array<char, 64> cause{};
    std::snprintf(cause.data(), cause.size(), "kf2: crashed, exception 0x%08lx\n", record.ExceptionCode);
    std::array<void *, backtrace_depth> frames{};
    write_report(cause.data(), Frames(frames).first(unwind(*exception->ContextRecord, frames)));
    return EXCEPTION_EXECUTE_HANDLER; // ends the program with the exception's code
}

void on_abort(int) {
    std::array<void *, backtrace_depth> frames{};
    write_report("kf2: crashed, abort\n",
                 Frames(frames).first(CaptureStackBackTrace(0, backtrace_depth, frames.data(), nullptr)));
    // Returning from here ends the program, as abort does.
}
} // namespace

void crash_handler_install(std::string_view directory) {
    const std::size_t length = directory.copy(report_directory.data(), report_directory.size() - 1);
    report_directory[length] = '\0';
    ULONG kept_back = overflow_stack_bytes;
    if (!SetThreadStackGuarantee(&kept_back))
        std::fprintf(stderr, "kf2: crash report: a stack overflow will not be reported\n");
    SetUnhandledExceptionFilter(on_exception);
    if (std::signal(SIGABRT, on_abort) == SIG_ERR)
        std::perror("kf2: crash report: signal");
}
} // namespace kf
