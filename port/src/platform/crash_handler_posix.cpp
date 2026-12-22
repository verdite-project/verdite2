// Crash reports on Linux: fatal signals, on their own stack. The handler only
// calls what is async-signal-safe.
#include "crash_handler.h"

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>

#include <execinfo.h>
#include <fcntl.h>
#include <ucontext.h>
#include <unistd.h>

namespace kf {
namespace {
constexpr std::size_t path_capacity = 1024;
constexpr int backtrace_depth = 64;
constexpr std::array fatal_signals = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
std::array<char, path_capacity> report_directory{};

void write_text(int fd, const char *text) {
    std::size_t left = std::strlen(text);
    while (left > 0) {
        const ssize_t wrote = ::write(fd, text, left);
        if (wrote <= 0)
            return;
        text += wrote;
        left -= static_cast<std::size_t>(wrote);
    }
}

// Hex digits of value into buffer, async-signal-safe.
const char *hexadecimal(unsigned long value, std::array<char, 24> &buffer) {
    char *end = buffer.data() + buffer.size() - 1;
    *end = '\0';
    do {
        *--end = "0123456789abcdef"[value & 15];
        value >>= 4;
    } while (value != 0);
    *--end = 'x';
    *--end = '0';
    return end;
}

// Digits of value into buffer, async-signal-safe.
const char *decimal(long value, std::array<char, 24> &buffer) {
    char *end = buffer.data() + buffer.size() - 1;
    *end = '\0';
    const bool negative = value < 0;
    unsigned long magnitude = negative ? 0ul - static_cast<unsigned long>(value) : static_cast<unsigned long>(value);
    do {
        *--end = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude != 0);
    if (negative)
        *--end = '-';
    return end;
}

// The faulting address and, on x86, the instruction and the stack's top two
// words: a jump through a bad function pointer leaves no frame to unwind.
void write_fault(int out, const siginfo_t *info, const void *context) {
    std::array<char, 24> digits{};
    write_text(out, "fault address: ");
    write_text(out, hexadecimal(reinterpret_cast<unsigned long>(info->si_addr), digits));
    write_text(out, "\n");
#if defined(__i386__)
    const auto *registers = static_cast<const ucontext_t *>(context)->uc_mcontext.gregs;
    const auto *stack = reinterpret_cast<const unsigned *>(registers[REG_ESP]);
    write_text(out, "eip: ");
    write_text(out, hexadecimal(static_cast<unsigned>(registers[REG_EIP]), digits));
    write_text(out, " stack top: ");
    write_text(out, hexadecimal(stack[0], digits));
    write_text(out, " ");
    write_text(out, hexadecimal(stack[1], digits));
    write_text(out, "\n");
#else
    (void)context;
#endif
}

void on_fatal_signal(int signal_number, siginfo_t *info, void *context) {
    std::array<char, 24> digits{};
    std::array<char, path_capacity + 48> path{};
    // Path: directory + "crash-" + seconds + ".txt", built without stdio.
    const char *seconds = decimal(static_cast<long>(std::time(nullptr)), digits);
    std::size_t at = 0;
    const std::array<const char *, 4> parts = {report_directory.data(), "crash-", seconds, ".txt"};
    for (const char *part : parts)
        for (const char *c = part; *c && at + 1 < path.size(); ++c)
            path[at++] = *c;
    const int fd = ::open(path.data(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    std::array<char, 24> signal_digits{};
    for (const int out : {fd, STDERR_FILENO}) {
        if (out < 0)
            continue;
        write_text(out, "kf2: crashed, signal ");
        write_text(out, decimal(signal_number, signal_digits));
        write_text(out, "\n");
        write_fault(out, info, context);
        write_text(out, crash_state_ready());
        write_text(out, "backtrace:\n");
        std::array<void *, backtrace_depth> frames{};
        backtrace_symbols_fd(frames.data(), backtrace(frames.data(), backtrace_depth), out);
    }
    if (fd >= 0) {
        ::close(fd);
        write_text(STDERR_FILENO, "kf2: crash report written to ");
        write_text(STDERR_FILENO, path.data());
        write_text(STDERR_FILENO, "\n");
    }
    // Die of the same signal, so the exit status and any core dump are the usual ones.
    std::signal(signal_number, SIG_DFL);
    std::raise(signal_number);
}
} // namespace

void crash_handler_install(std::string_view directory) {
    const std::size_t length = std::min(directory.size(), report_directory.size() - 1);
    std::memcpy(report_directory.data(), directory.data(), length);
    report_directory[length] = '\0';
    // Load the unwinder now; its first use in a handler would allocate.
    std::array<void *, 1> warm{};
    backtrace(warm.data(), 1);
    // Its own stack, so a stack overflow can still be reported.
    static std::array<char, 1 << 16> alternate_stack;
    stack_t stack{};
    stack.ss_sp = alternate_stack.data();
    stack.ss_size = alternate_stack.size();
    if (sigaltstack(&stack, nullptr) != 0)
        std::perror("kf2: crash report: sigaltstack");
    struct sigaction action {};
    action.sa_sigaction = on_fatal_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESETHAND | SA_SIGINFO | SA_ONSTACK;
    for (const int signal_number : fatal_signals)
        if (sigaction(signal_number, &action, nullptr) != 0)
            std::perror("kf2: crash report: sigaction");
}
} // namespace kf
