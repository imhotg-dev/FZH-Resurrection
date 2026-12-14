// SPDX-FileCopyrightText: Copyright 2024-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstring>
#include "common/arch.h"
#include "common/assert.h"
#include "common/assert_scope.h"
#include "common/crash_reporter.h"
#include "common/decoder.h"
#include "common/signal_context.h"
#include "core/libraries/kernel/threads/exception.h"
#include "core/guest_trace.h"
#include "core/red_zone.h"
#include "core/signals.h"
#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
#include "core/fex/fex_guest_engine.h"
#endif
#include "emulator.h"

#ifdef _WIN32
#include <atomic>
#include <csignal>
#include <string>
#include <windows.h>
static constexpr DWORD MS_VC_EXCEPTION = 0x406D1388;
#else
#include <csignal>
#include <pthread.h>
#include <unistd.h>
#ifdef ARCH_X86_64
#include <Zydis/Formatter.h>
#endif
#endif

#ifndef _WIN32
namespace Libraries::Kernel {
void SigactionHandler(int native_signum, siginfo_t* inf, ucontext_t* raw_context);
extern std::array<OrbisKernelExceptionHandler, 32> Handlers;
} // namespace Libraries::Kernel
#endif

namespace Core {

#if defined(_WIN32)

static constexpr DWORD CPP_EXCEPTION = 0xE06D7363;

static std::string ModuleName(HMODULE module) {
    char name[MAX_PATH] = "?";
    if (module != nullptr) {
        GetModuleFileNameA(module, name, sizeof(name));
    }
    const char* file = std::strrchr(name, '\\');
    return file ? file + 1 : name;
}

/// The thrown types of a C++ exception (MSVC ABI, also used by clang-cl), most derived first,
/// and its message when it is a std::exception.
static void DescribeCppException(const EXCEPTION_RECORD& record, std::string& types,
                                 std::string& message) {
    if (record.NumberParameters < 4) {
        return;
    }
    const auto* info = record.ExceptionInformation;
    const auto object = info[1];
    const auto* throw_info = reinterpret_cast<const s32*>(info[2]);
    const auto image = info[3];
    bool is_std_exception = false;
    if (throw_info != nullptr && image != 0) {
        const auto* list = reinterpret_cast<const s32*>(image + throw_info[3]);
        for (s32 t = 0; t < list[0] && t < 8; ++t) {
            const auto* catchable = reinterpret_cast<const s32*>(image + list[1 + t]);
            const char* name = reinterpret_cast<const char*>(image + catchable[1] + 16);
            types += t == 0 ? name : fmt::format(" {}", name);
            is_std_exception |= std::strcmp(name, ".?AVexception@std@@") == 0;
        }
    }
    if (is_std_exception && object != 0) {
        message = reinterpret_cast<const std::exception*>(object)->what();
    }
}

/// A C++ exception seen first-chance: it may well be caught where it was thrown, often inside a
/// DLL of someone else's (an OpenXR runtime), so it is only noted. One that ends the process is
/// reported by TopLevelFilter or the terminate handler.
static void NoteCppException(const EXCEPTION_RECORD& record) {
    static std::atomic<u64> seen{};
    const u64 n = seen.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > 8 && (n & (n - 1)) != 0) {
        return;
    }
    std::string types;
    std::string message;
    DescribeCppException(record, types, message);
    // Thrown by the logger, perhaps with its lock held: logging it here could deadlock.
    if (types.find("@spdlog@@") != std::string::npos) {
        return;
    }
    const HMODULE module =
        record.NumberParameters >= 4 ? reinterpret_cast<HMODULE>(record.ExceptionInformation[3])
                                     : nullptr;
    LOG_WARNING(Debug, "C++ exception #{} thrown in {} (left to its handler): {} {}", n,
                ModuleName(module), types.empty() ? "?" : types, message);
}

static void LogCppExceptionDetails(const EXCEPTION_RECORD& record) {
    std::string types;
    std::string message;
    DescribeCppException(record, types, message);
    if (!types.empty()) {
        LOG_CRITICAL(Debug, "C++ exception type: {}", types);
    }
    if (!message.empty()) {
        LOG_CRITICAL(Debug, "C++ exception message: {}", message);
    }
    if (record.NumberParameters >= 4) {
        LOG_CRITICAL(Debug, "C++ exception thrown in {}",
                     ModuleName(reinterpret_cast<HMODULE>(record.ExceptionInformation[3])));
    }
}

static LPTOP_LEVEL_EXCEPTION_FILTER previous_top_level_filter = nullptr;

/// An exception no handler took: the process ends. The vectored handler has already reported
/// every kind but C++ exceptions.
static LONG WINAPI TopLevelFilter(EXCEPTION_POINTERS* pExp) noexcept {
    if (pExp != nullptr && pExp->ExceptionRecord != nullptr &&
        pExp->ExceptionRecord->ExceptionCode == CPP_EXCEPTION) {
        LOG_CRITICAL(Debug, "Unhandled Exception code {:#x} at {}: a C++ exception nothing caught",
                     CPP_EXCEPTION, pExp->ExceptionRecord->ExceptionAddress);
        LogCppExceptionDetails(*pExp->ExceptionRecord);
        Common::Singleton<Core::Emulator>::Instance()->Shutdown();
    }
    return previous_top_level_filter != nullptr ? previous_top_level_filter(pExp)
                                                : EXCEPTION_CONTINUE_SEARCH;
}

/// std::terminate's default on host threads ends in abort(); SIGABRT's handler is process-wide.
static void AbortHandler(int) {
    LOG_CRITICAL(Debug, "Unhandled Exception: abort() called (std::terminate without a handler, "
                        "most likely a C++ exception nothing caught)");
    Common::Singleton<Core::Emulator>::Instance()->Shutdown();
}

static LONG WINAPI SignalHandler(EXCEPTION_POINTERS* pExp) noexcept {
    const auto* signals = Signals::Instance();
    DWORD code = 0;
    PVOID address = nullptr;

    if (pExp != nullptr && pExp->ExceptionRecord != nullptr) {
        code = pExp->ExceptionRecord->ExceptionCode;
        address = pExp->ExceptionRecord->ExceptionAddress;
    }

    if (code == EXCEPTION_BREAKPOINT && RedZone::HandleProbe(pExp)) {
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if ((code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP) &&
        GuestTrace::HandleException(pExp)) {
        RedZone::OnHandledFault(reinterpret_cast<u64>(address));
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    const u64 fault_rip = pExp != nullptr && pExp->ContextRecord != nullptr
                              ? pExp->ContextRecord->Rip
                              : reinterpret_cast<u64>(address);

    bool handled = false;
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
        handled = signals->DispatchAccessViolation(
            pExp, reinterpret_cast<void*>(pExp->ExceptionRecord->ExceptionInformation[1]));
        break;
    case EXCEPTION_ILLEGAL_INSTRUCTION:
        handled = signals->DispatchIllegalInstruction(pExp);
        break;
    case DBG_PRINTEXCEPTION_C:
    case DBG_PRINTEXCEPTION_WIDE_C:
        // Used by OutputDebugString functions.
        return EXCEPTION_CONTINUE_EXECUTION;
    case MS_VC_EXCEPTION:
        LOG_DEBUG(Debug, "Pass MS_VC_EXCEPTION at {} to handler", address);
        return EXCEPTION_EXECUTE_HANDLER;
    default:
        break;
    }

    if (handled) {
        RedZone::OnHandledFault(fault_rip);
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    // A C++ exception is seen here before any catch: thrown where it is caught on purpose (work
    // on data from outside, such as a shader pack, whose failure is contained), or by a DLL that
    // catches its own. Whether nothing catches it is known only later: TopLevelFilter.
    if (code == CPP_EXCEPTION) {
        if (!Common::ThrowOnAssert::Active() && pExp->ExceptionRecord != nullptr) {
            NoteCppException(*pExp->ExceptionRecord);
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // Breakpoints almost certainly come from our asserts/unreachables, no need to log it again.
    if (code != EXCEPTION_BREAKPOINT) {
        LOG_CRITICAL(Debug, "Unhandled Exception code {:#x} at {}", code, address);
        if (code == EXCEPTION_ACCESS_VIOLATION && pExp && pExp->ExceptionRecord &&
            pExp->ExceptionRecord->NumberParameters >= 2) {
            LOG_CRITICAL(Debug, "Access violation operation={} target={:#x}",
                         pExp->ExceptionRecord->ExceptionInformation[0],
                         pExp->ExceptionRecord->ExceptionInformation[1]);
        }
#if defined(ARCH_X86_64)
        if (pExp && pExp->ContextRecord) {
            const auto& c = *pExp->ContextRecord;
            LOG_CRITICAL(Debug,
                         "Fault context rip={:#x} rsp={:#x} rbp={:#x} rax={:#x} rbx={:#x} "
                         "rcx={:#x} rdx={:#x} rsi={:#x} rdi={:#x} r8={:#x} r9={:#x}",
                         c.Rip, c.Rsp, c.Rbp, c.Rax, c.Rbx, c.Rcx, c.Rdx, c.Rsi, c.Rdi,
                         c.R8, c.R9);
            LOG_CRITICAL(Debug,
                         "Fault context r10={:#x} r11={:#x} r12={:#x} r13={:#x} r14={:#x} r15={:#x}",
                         c.R10, c.R11, c.R12, c.R13, c.R14, c.R15);
            // SysV leaf functions keep live locals below RSP. These include the
            // saved output pointer in Farpoint's failing index-generation routine.
            // Only read on a fatal fault; never dereference a possibly damaged stack.
            if (c.Rsp >= 128) {
                u64 red_zone[16]{};
                SIZE_T red_zone_read{};
                if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(c.Rsp - 128),
                                      red_zone, sizeof(red_zone), &red_zone_read)) {
                    for (SIZE_T i = 0; i < red_zone_read / sizeof(u64); ++i) {
                        LOG_CRITICAL(Debug, "Fault stack -{:#x}: {:#x}",
                                     128 - i * sizeof(u64), red_zone[i]);
                    }
                }
            }
            // Read safely: an invalid guest stack must not fault the handler again.
            u64 stack[16]{};
            SIZE_T bytes_read{};
            if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(c.Rsp),
                                  stack, sizeof(stack), &bytes_read)) {
                for (SIZE_T i = 0; i < bytes_read / sizeof(u64); ++i) {
                    LOG_CRITICAL(Debug, "Fault stack +{:#x}: {:#x}", i * sizeof(u64), stack[i]);
                }
            }
            MEMORY_BASIC_INFORMATION region{};
            if (VirtualQuery(address, &region, sizeof(region))) {
                LOG_CRITICAL(Debug, "Fault code region base={} allocation={} size={:#x} "
                                    "protection={:#x} type={:#x}",
                             region.BaseAddress, region.AllocationBase, region.RegionSize,
                             region.Protect, region.Type);
            }
        }
#endif
        // Where it came from: each caller as its module and the place in it.
        void* frames[32];
        const USHORT count = CaptureStackBackTrace(0, 32, frames, nullptr);
        for (USHORT i = 0; i < count; ++i) {
            HMODULE module = nullptr;
            char name[MAX_PATH] = "?";
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   static_cast<LPCSTR>(frames[i]), &module)) {
                GetModuleFileNameA(module, name, sizeof(name));
            }
            const char* file = std::strrchr(name, '\\');
            LOG_CRITICAL(Debug, "  {} + {:#x}", file ? file + 1 : name,
                         reinterpret_cast<uintptr_t>(frames[i]) -
                             reinterpret_cast<uintptr_t>(module));
        }
        Common::Singleton<Core::Emulator>::Instance()->Shutdown();
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

#else

static std::string DisassembleInstruction(void* code_address) {
    char buffer[256] = "<unable to decode>";

#ifdef ARCH_X86_64
    ZydisDecodedInstruction instruction;
    ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
    const auto status =
        Common::Decoder::Instance()->decodeInstruction(instruction, operands, code_address);
    if (ZYAN_SUCCESS(status)) {
        ZydisFormatter formatter;
        ZydisFormatterInit(&formatter, ZYDIS_FORMATTER_STYLE_INTEL);
        ZydisFormatterFormatInstruction(&formatter, &instruction, operands,
                                        instruction.operand_count_visible, buffer, sizeof(buffer),
                                        reinterpret_cast<u64>(code_address), ZYAN_NULL);
    }
#endif

    return buffer;
}

#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
/// Reads a word of guest memory that may not be mapped. The kernel does the copy, so a bad
/// address is an error return rather than a second fault inside the fault handler.
static bool ReadGuestWord(u64 address, u64* value) {
    static int pipe_ends[2] = {-1, -1};
    if (pipe_ends[0] < 0 && pipe(pipe_ends) != 0) {
        return false;
    }
    if (write(pipe_ends[1], reinterpret_cast<const void*>(address), sizeof(*value)) !=
        static_cast<ssize_t>(sizeof(*value))) {
        return false;
    }
    return read(pipe_ends[0], value, sizeof(*value)) == static_cast<ssize_t>(sizeof(*value));
}

/// The return addresses up the guest's call stack, found through its frame pointers.
static std::string GuestCallers(u64 frame) {
    std::string callers;
    for (int depth = 0; depth < 24 && frame != 0 && (frame & 7) == 0; ++depth) {
        u64 next = 0;
        u64 return_address = 0;
        if (!ReadGuestWord(frame, &next) || !ReadGuestWord(frame + 8, &return_address)) {
            break;
        }
        callers += fmt::format(" {:#x}", return_address);
        if (next <= frame) {
            break;
        }
        frame = next;
    }
    return callers;
}
#endif

void SignalHandler(int sig, siginfo_t* info, void* raw_context) {
    Common::ReportCrash(raw_context, sig, info);
    const auto* signals = Signals::Instance();

    auto* code_address = Common::GetRip(raw_context);

    switch (sig) {
    case SIGBUS:
    case SIGSEGV: {
#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
        if (sig == SIGBUS && ::Core::Fex::HandleGuestSignal(sig, info, raw_context)) {
            return;
        }
#endif
        const bool is_write = Common::IsWriteError(raw_context);
        if (!signals->DispatchAccessViolation(raw_context, info->si_addr)) {
            // If the guest has installed a custom signal handler, and the access violation didn't
            // come from HLE memory tracking, pass the signal on
            if (Libraries::Kernel::Handlers[Libraries::Kernel::NativeToOrbisSignal(sig)]) {
                Libraries::Kernel::SigactionHandler(sig, info,
                                                    reinterpret_cast<ucontext_t*>(raw_context));
                return;
            }
#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
            uint64_t guest_rip = 0;
            uint64_t guest_rax = 0;
            if (::Core::Fex::BachataQueryGuestRipSyscall(&guest_rip, &guest_rax)) {
                LOG_CRITICAL(Debug, "FEX guest state at fault: rip={:#x} rax={:#x}", guest_rip,
                             guest_rax);
            }
            // When the fault is inside an HLE function this tells which call it was: the first
            // arguments, and who made it.
            uint64_t gprs[16]{};
            if (::Core::Fex::BachataQueryGuestRegisters(gprs)) {
                const uint64_t rsp = gprs[4];
                uint64_t return_address = 0;
                if ((rsp & 7) == 0) {
                    ReadGuestWord(rsp, &return_address);
                }
                LOG_CRITICAL(Debug,
                             "FEX guest registers: rdi={:#x} rsi={:#x} rdx={:#x} rcx={:#x} "
                             "rsp={:#x} return address={:#x}",
                             gprs[7], gprs[6], gprs[2], gprs[1], rsp, return_address);
                LOG_CRITICAL(Debug, "FEX guest callers:{}", GuestCallers(gprs[5]));
            }
#endif
            UNREACHABLE_MSG("Unhandled access violation at code address {}: {} address {}",
                            fmt::ptr(code_address), is_write ? "Write to" : "Read from",
                            fmt::ptr(info->si_addr));
        }
        break;
    }
    case SIGILL:
        if (!signals->DispatchIllegalInstruction(raw_context)) {
            if (Libraries::Kernel::Handlers[Libraries::Kernel::NativeToOrbisSignal(sig)]) {
                Libraries::Kernel::SigactionHandler(sig, info,
                                                    reinterpret_cast<ucontext_t*>(raw_context));
                return;
            }
            UNREACHABLE_MSG("Unhandled illegal instruction at code address {}: {}",
                            fmt::ptr(code_address), DisassembleInstruction(code_address));
        }
        break;
    default:
        if (sig == SIGSLEEP) {
            // Sleep thread until signal is received again
            sigset_t sigset;
            sigemptyset(&sigset);
            sigaddset(&sigset, SIGSLEEP);
            sigwait(&sigset, &sig);
        }
        break;
    }
}

#endif

SignalDispatch::SignalDispatch() {
    Common::InitCrashReporter();
#if defined(_WIN32)
    ASSERT_MSG(handle = AddVectoredExceptionHandler(0, SignalHandler),
               "Failed to register exception handler.");
    previous_top_level_filter = SetUnhandledExceptionFilter(TopLevelFilter);
    std::signal(SIGABRT, AbortHandler);
#else
    struct sigaction action{};
    action.sa_sigaction = SignalHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);

    ASSERT_MSG(sigaction(SIGSEGV, &action, nullptr) == 0 &&
                   sigaction(SIGBUS, &action, nullptr) == 0,
               "Failed to register access violation signal handler.");
    ASSERT_MSG(sigaction(SIGILL, &action, nullptr) == 0,
               "Failed to register illegal instruction signal handler.");
    ASSERT_MSG(sigaction(SIGSLEEP, &action, nullptr) == 0,
               "Failed to register sleep signal handler.");
#endif
}

SignalDispatch::~SignalDispatch() {
#if defined(_WIN32)
    ASSERT_MSG(RemoveVectoredExceptionHandler(handle), "Failed to remove exception handler.");
    SetUnhandledExceptionFilter(previous_top_level_filter);
    std::signal(SIGABRT, SIG_DFL);
#else
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    action.sa_flags = 0;
    sigemptyset(&action.sa_mask);

    ASSERT_MSG(sigaction(SIGSEGV, &action, nullptr) == 0 &&
                   sigaction(SIGBUS, &action, nullptr) == 0,
               "Failed to remove access violation signal handler.");
    ASSERT_MSG(sigaction(SIGILL, &action, nullptr) == 0,
               "Failed to remove illegal instruction signal handler.");
#endif
}

bool SignalDispatch::DispatchAccessViolation(void* context, void* fault_address) const {
    for (const auto& [handler, _] : access_violation_handlers) {
        if (handler(context, fault_address)) {
            return true;
        }
    }
    return false;
}

bool SignalDispatch::DispatchIllegalInstruction(void* context) const {
    for (const auto& [handler, _] : illegal_instruction_handlers) {
        if (handler(context)) {
            return true;
        }
    }
    return false;
}

} // namespace Core
