// Bourne (PC only): crash reporter for play-testing. An exception nothing else handled (the SDK's vectored handler
// sees guest faults first) is written to the log with its code, address and a symbolized host stack (generated
// functions show as sub_82XXXXXX, which is the guest address), and a minidump crash_<time>.dmp goes next to the log.
#include <rex/platform.h>

#if REX_PLATFORM_WIN32
#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>

#include <algorithm>
#include <csignal>
#include <cstring>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <rex/logging.h>

#include <chrono>
#include <cstdint>

#include "renderdoc_app.h"
#include "renut_engine/perf/frame_stats.h"  // LastRenderFrameNs, the stall sampler

#pragma comment(lib, "dbghelp.lib")

namespace {

LPTOP_LEVEL_EXCEPTION_FILTER g_previous_filter = nullptr;
volatile LONG g_in_crash = 0;

const char* CodeName(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    case 0xC0000409: return "fast fail / stack buffer overrun";
    case 0xC0000374: return "heap corruption";
    default: return "exception";
  }
}

void LogStack(CONTEXT* source) {
  HANDLE process = GetCurrentProcess();
  SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
  SymInitialize(process, nullptr, TRUE);

  CONTEXT ctx = *source;
  STACKFRAME64 frame = {};
  frame.AddrPC.Offset = ctx.Rip;
  frame.AddrPC.Mode = AddrModeFlat;
  frame.AddrFrame.Offset = ctx.Rbp;
  frame.AddrFrame.Mode = AddrModeFlat;
  frame.AddrStack.Offset = ctx.Rsp;
  frame.AddrStack.Mode = AddrModeFlat;

  alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
  for (int i = 0; i < 32; ++i) {
    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame, &ctx, nullptr,
                     SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
        frame.AddrPC.Offset == 0) {
      break;
    }
    const DWORD64 pc = frame.AddrPC.Offset;
    char module[MAX_PATH] = "?";
    const DWORD64 base = SymGetModuleBase64(process, pc);
    if (base) {
      GetModuleFileNameA(reinterpret_cast<HMODULE>(base), module, MAX_PATH);
    }
    const char* module_name = strrchr(module, '\\') ? strrchr(module, '\\') + 1 : module;

    auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    DWORD64 displacement = 0;
    if (SymFromAddr(process, pc, &displacement, symbol)) {
      REXLOG_CRITICAL("[crash]   #{:02} {}!{}+0x{:X}", i, module_name, symbol->Name, displacement);
    } else {
      REXLOG_CRITICAL("[crash]   #{:02} {}+0x{:X}", i, module_name, pc - base);
    }
  }
  SymCleanup(process);
}

void WriteDump(EXCEPTION_POINTERS* info) {
  char name[MAX_PATH];
  std::time_t now = std::time(nullptr);
  std::tm local = {};
  localtime_s(&local, &now);
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  if (char* slash = strrchr(exe_dir, '\\')) *slash = '\0';
  std::snprintf(name, sizeof(name), "%s\\logs\\crash_%04d%02d%02d_%02d%02d%02d.dmp", exe_dir, local.tm_year + 1900,
                local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
  HANDLE file = CreateFileA(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  MINIDUMP_EXCEPTION_INFORMATION exception = {GetCurrentThreadId(), info, FALSE};
  // Threads, stacks and the memory they point at; not the 4 GB guest arena.
  const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory |
                                               MiniDumpWithUnloadedModules);
  MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, &exception, nullptr, nullptr);
  CloseHandle(file);
  REXLOG_CRITICAL("[crash] minidump: {}", name);
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
  if (InterlockedExchange(&g_in_crash, 1) != 0) {
    return EXCEPTION_CONTINUE_SEARCH;  // a second crash while reporting the first
  }
  const EXCEPTION_RECORD* record = info->ExceptionRecord;
  REXLOG_CRITICAL("[crash] {} (0x{:08X}) at 0x{:016X} on thread {}", CodeName(record->ExceptionCode),
                  record->ExceptionCode, reinterpret_cast<uintptr_t>(record->ExceptionAddress),
                  GetCurrentThreadId());
  if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2) {
    const ULONG_PTR address = record->ExceptionInformation[1];
    const char* what = record->ExceptionInformation[0] == 1 ? "write" : record->ExceptionInformation[0] == 8
                                                                            ? "execute" : "read";
    // The guest arena is mapped at 0x100000000 (virtual) and 0x200000000 (physical): show the guest address too.
    if (address >= 0x100000000ull && address < 0x300000000ull) {
      REXLOG_CRITICAL("[crash] {} of host 0x{:X} = guest 0x{:08X}", what, address,
                      static_cast<uint32_t>(address & 0xFFFFFFFFull));
    } else {
      REXLOG_CRITICAL("[crash] {} of host 0x{:X} (outside the guest arena)", what, address);
    }
  }
  LogStack(info->ContextRecord);
  WriteDump(info);
  rex::FlushLogging();
  return g_previous_filter ? g_previous_filter(info) : EXCEPTION_CONTINUE_SEARCH;
}

// The SDK's fatal errors (REX_FATAL: "Call to invalid or unregistered function", asserts) end in std::abort, which
// no exception filter sees. Their host stack runs through the generated functions, so it is the guest call chain.
void AbortHandler(int) {
  if (InterlockedExchange(&g_in_crash, 1) != 0) return;
  REXLOG_CRITICAL("[crash] abort (SDK fatal error) on thread {}; host stack (sub_82XXXXXX = guest function):",
                  GetCurrentThreadId());
  CONTEXT context = {};
  RtlCaptureContext(&context);
  LogStack(&context);
  rex::FlushLogging();
}

// BOURNE_STACKS_AT_S=<s>[,<s>...]: at each of these times, log every thread's stack (hangs and stalls). Each thread is
// suspended only while its frames are collected (unwind tables, no allocation, no logging), then symbolized.
constexpr int kMaxSampleFrames = 24;

int CollectFrames(HANDLE thread, DWORD64* frames) {
  CONTEXT ctx = {};
  ctx.ContextFlags = CONTEXT_FULL;
  if (!GetThreadContext(thread, &ctx)) return 0;
  int n = 0;
  while (n < kMaxSampleFrames && ctx.Rip) {
    frames[n++] = ctx.Rip;
    DWORD64 image_base = 0;
    PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(ctx.Rip, &image_base, nullptr);
    if (entry) {
      PVOID handler_data = nullptr;
      DWORD64 establisher = 0;
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, ctx.Rip, entry, &ctx, &handler_data, &establisher, nullptr);
    } else {
      if (!ctx.Rsp) break;
      ctx.Rip = *reinterpret_cast<DWORD64*>(ctx.Rsp);  // a leaf function: the return address is on top
      ctx.Rsp += 8;
    }
  }
  return n;
}

void LogAllStacks(int sample) {
  struct Sample {
    DWORD id;
    int count;
    DWORD64 frames[kMaxSampleFrames];
  };
  static Sample samples[256];
  int sampled = 0;
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snapshot == INVALID_HANDLE_VALUE) return;
  THREADENTRY32 te = {sizeof(te)};
  for (BOOL ok = Thread32First(snapshot, &te); ok && sampled < 256; ok = Thread32Next(snapshot, &te)) {
    if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
    HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
                               te.th32ThreadID);
    if (!thread) continue;
    if (SuspendThread(thread) != DWORD(-1)) {
      samples[sampled].id = te.th32ThreadID;
      samples[sampled].count = CollectFrames(thread, samples[sampled].frames);
      ResumeThread(thread);
      ++sampled;
    }
    CloseHandle(thread);
  }
  CloseHandle(snapshot);

  HANDLE process = GetCurrentProcess();
  SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(process, nullptr, TRUE);
  alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
  REXLOG_INFO("[stacks] sample {}: {} threads", sample, sampled);
  for (int t = 0; t < sampled; ++t) {
    std::string line;
    for (int i = 0; i < samples[t].count; ++i) {
      auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
      symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
      symbol->MaxNameLen = 255;
      DWORD64 displacement = 0;
      char frame[300];
      if (SymFromAddr(process, samples[t].frames[i], &displacement, symbol)) {
        const char* name = symbol->Name;
        if (std::strncmp(name, "__imp__", 7) == 0) name += 7;  // generated functions: sub_82XXXXXX
        std::snprintf(frame, sizeof(frame), "%s%s+0x%llX", i ? " < " : "", name,
                      static_cast<unsigned long long>(displacement));
      } else {
        std::snprintf(frame, sizeof(frame), "%s0x%llX", i ? " < " : "",
                      static_cast<unsigned long long>(samples[t].frames[i]));
      }
      line += frame;
    }
    std::string name;
    if (HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, samples[t].id)) {
      PWSTR description = nullptr;
      if (SUCCEEDED(GetThreadDescription(thread, &description)) && description) {
        for (const wchar_t* c = description; *c; ++c) name += char(*c < 128 ? *c : '?');
        LocalFree(description);
      }
      CloseHandle(thread);
    }
    REXLOG_INFO("[stacks] t{} '{}': {}", samples[t].id, name, line);
  }
  SymCleanup(process);
  rex::FlushLogging();
}

DWORD WINAPI StackSamplerThread(LPVOID) {
  char value[256] = {};
  GetEnvironmentVariableA("BOURNE_STACKS_AT_S", value, sizeof(value));
  int elapsed = 0, sample = 0;
  for (char* p = value; *p;) {
    const int at = std::atoi(p);
    if (at > elapsed) {
      Sleep(DWORD(at - elapsed) * 1000);
      elapsed = at;
    }
    LogAllStacks(++sample);
    while (*p && *p != ',') ++p;
    if (*p == ',') ++p;
  }
  return 0;
}

// BOURNE_STALL_SAMPLE_MS=<ms>: when the renderer's thread has not finished a frame for that long (a hitch), log every
// thread's stack once in that stall, up to BOURNE_STALL_SAMPLES (default 12) stalls. What the render thread is in, and
// which thread holds what it waits for.
DWORD WINAPI StallSamplerThread(LPVOID) {
  char value[16] = {}, count[16] = {};
  GetEnvironmentVariableA("BOURNE_STALL_SAMPLE_MS", value, sizeof(value));
  GetEnvironmentVariableA("BOURNE_STALL_SAMPLES", count, sizeof(count));
  const uint64_t limit_ns = uint64_t(std::max(20, std::atoi(value))) * 1000000ull;
  const int max_samples = count[0] ? std::max(1, std::atoi(count)) : 12;
  uint64_t sampled_frame = 0;
  for (int sample = 0; sample < max_samples;) {
    Sleep(5);
    const uint64_t last = renut::frame_stats::LastRenderFrameNs();
    if (!last || last == sampled_frame) continue;
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now().time_since_epoch())
                                      .count());
    if (now - last < limit_ns) continue;
    sampled_frame = last;  // once a stall
    REXLOG_INFO("[stall] render thread without a finished frame for {} ms", (now - last) / 1000000ull);
    LogAllStacks(1000 + ++sample);
  }
  return 0;
}

// BOURNE_WATCH_VA=<guest hex address>: a hardware write watchpoint (debug register 0, 4 bytes) on that guest address
// in every thread; each of the first writes logs the writer's stack (generated functions = the guest code that wrote).
// Guest virtual memory is mapped at host 0x100000000 + guest address.
constexpr DWORD64 kGuestVirtualBase = 0x100000000ull;
DWORD64 g_watch_host = 0;
volatile LONG g_watch_hits = 0;

LONG WINAPI WatchHandler(EXCEPTION_POINTERS* info) {
  if (info->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(info->ContextRecord->Dr6 & 1))
    return EXCEPTION_CONTINUE_SEARCH;
  info->ContextRecord->Dr6 = 0;
  const uint32_t now = _byteswap_ulong(*reinterpret_cast<const uint32_t*>(g_watch_host));
  // BOURNE_WATCH_VALUE=<hex>: log only the writes that leave this value (the address may be reused heap memory).
  static const uint32_t wanted = [] {
    char v[32] = {};
    return GetEnvironmentVariableA("BOURNE_WATCH_VALUE", v, sizeof(v)) ? uint32_t(std::strtoul(v, nullptr, 16))
                                                                         : 0u;
  }();
  if (wanted && now != wanted) return EXCEPTION_CONTINUE_EXECUTION;
  if (InterlockedIncrement(&g_watch_hits) <= 8) {
    REXLOG_INFO("[watch] write to guest {:08X} (now {:08X}) on thread {}:",
                static_cast<uint32_t>(g_watch_host - kGuestVirtualBase), now, GetCurrentThreadId());
    LogStack(info->ContextRecord);
    rex::FlushLogging();
  }
  return EXCEPTION_CONTINUE_EXECUTION;
}

DWORD WINAPI WatchArmThread(LPVOID) {
  static DWORD armed[1024];
  int armed_count = 0;
  for (;;) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
      THREADENTRY32 te = {sizeof(te)};
      for (BOOL ok = Thread32First(snapshot, &te); ok; ok = Thread32Next(snapshot, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
        bool done = false;
        for (int i = 0; i < armed_count && !done; ++i) done = armed[i] == te.th32ThreadID;
        if (done || armed_count >= 1024) continue;
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE,
                                   te.th32ThreadID);
        if (!thread) continue;
        if (SuspendThread(thread) != DWORD(-1)) {
          CONTEXT ctx = {};
          ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
          if (GetThreadContext(thread, &ctx)) {
            ctx.Dr0 = g_watch_host;
            ctx.Dr7 = (ctx.Dr7 & ~0xF0003ull) | 1ull | (1ull << 16) | (3ull << 18);  // L0, write, 4 bytes
            SetThreadContext(thread, &ctx);
          }
          ResumeThread(thread);
          armed[armed_count++] = te.th32ThreadID;
        }
        CloseHandle(thread);
      }
      CloseHandle(snapshot);
    }
    Sleep(1);
  }
}

// BOURNE_RENDERDOC_CAPTURE_AT_S=<s>[,<s>...]: with RenderDoc attached (renderdoccmd capture), capture the frame at
// each of these times through RenderDoc's in-application API (renderdoc_app.h); nothing happens without RenderDoc.
DWORD WINAPI RenderDocCaptureThread(LPVOID) {
  char value[128] = {};
  GetEnvironmentVariableA("BOURNE_RENDERDOC_CAPTURE_AT_S", value, sizeof(value));
  int elapsed = 0;
  for (char* p = value; *p;) {
    const int at = std::atoi(p);
    if (at > elapsed) {
      Sleep(DWORD(at - elapsed) * 1000);
      elapsed = at;
    }
    HMODULE module = GetModuleHandleA("renderdoc.dll");
    auto get_api = module ? reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI")) : nullptr;
    RENDERDOC_API_1_6_0* api = nullptr;
    if (get_api && get_api(eRENDERDOC_API_Version_1_6_0, reinterpret_cast<void**>(&api)) == 1 && api) {
      api->TriggerCapture();
      REXLOG_INFO("[renderdoc] capture triggered at {} s", at);
    } else {
      REXLOG_WARN("[renderdoc] not attached: run the game under renderdoccmd capture");
    }
    while (*p && *p != ',') ++p;
    if (*p == ',') ++p;
  }
  return 0;
}

// BOURNE_RENDERDOC_BURST=<n>: with RenderDoc attached, pressing F11 captures the next n frames in a row (to catch a
// glitch that shows in one frame of many).
DWORD WINAPI RenderDocBurstThread(LPVOID) {
  char value[16] = {};
  GetEnvironmentVariableA("BOURNE_RENDERDOC_BURST", value, sizeof(value));
  const uint32_t frames = uint32_t(std::max(1, std::atoi(value)));
  bool was_down = false;
  for (;;) {
    Sleep(50);
    const bool down = (GetAsyncKeyState(VK_F11) & 0x8000) != 0;
    if (down && !was_down) {
      HMODULE module = GetModuleHandleA("renderdoc.dll");
      auto get_api = module ? reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI")) : nullptr;
      RENDERDOC_API_1_6_0* api = nullptr;
      if (get_api && get_api(eRENDERDOC_API_Version_1_6_0, reinterpret_cast<void**>(&api)) == 1 && api) {
        api->TriggerMultiFrameCapture(frames);
        REXLOG_INFO("[renderdoc] burst of {} frames triggered (F11)", frames);
      } else {
        REXLOG_WARN("[renderdoc] F11: not attached, run the game under renderdoccmd capture");
      }
    }
    was_down = down;
  }
}

// BOURNE_CRASH_TEST=<seconds>: crash a host thread on purpose after that long, to check the reporter itself.
DWORD WINAPI CrashTestThread(LPVOID seconds) {
  Sleep(static_cast<DWORD>(reinterpret_cast<uintptr_t>(seconds)) * 1000);
  *reinterpret_cast<volatile int*>(0x10) = 1;
  return 0;
}

struct Install {
  Install() {
    g_previous_filter = SetUnhandledExceptionFilter(CrashFilter);
    std::signal(SIGABRT, AbortHandler);
    char value[16] = {};
    if (GetEnvironmentVariableA("BOURNE_STACKS_AT_S", value, sizeof(value))) {
      CreateThread(nullptr, 0, StackSamplerThread, nullptr, 0, nullptr);
    }
    char stall[16] = {};
    if (GetEnvironmentVariableA("BOURNE_STALL_SAMPLE_MS", stall, sizeof(stall))) {
      CreateThread(nullptr, 0, StallSamplerThread, nullptr, 0, nullptr);
    }
    char burst[8] = {};
    if (GetEnvironmentVariableA("BOURNE_RENDERDOC_BURST", burst, sizeof(burst))) {
      CreateThread(nullptr, 0, RenderDocBurstThread, nullptr, 0, nullptr);
    }
    char renderdoc_at[8] = {};
    if (GetEnvironmentVariableA("BOURNE_RENDERDOC_CAPTURE_AT_S", renderdoc_at, sizeof(renderdoc_at))) {
      CreateThread(nullptr, 0, RenderDocCaptureThread, nullptr, 0, nullptr);
    }
    char watch[32] = {};
    if (GetEnvironmentVariableA("BOURNE_WATCH_VA", watch, sizeof(watch))) {
      g_watch_host = kGuestVirtualBase + std::strtoull(watch, nullptr, 16);
      AddVectoredExceptionHandler(1, WatchHandler);
      CreateThread(nullptr, 0, WatchArmThread, nullptr, 0, nullptr);
    }
    if (GetEnvironmentVariableA("BOURNE_CRASH_TEST", value, sizeof(value)) && std::atoi(value) > 0) {
      CreateThread(nullptr, 0, CrashTestThread, reinterpret_cast<LPVOID>(static_cast<uintptr_t>(std::atoi(value))), 0,
                   nullptr);
    }
  }
} g_install;

}  // namespace
#endif
