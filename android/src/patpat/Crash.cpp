#include "Crash.h"

#include "game/Signatures.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <signal.h>
#include <string_view>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

// Where this library starts and ends, from the linker.
extern "C" char const __ehdr_start[] __attribute__((visibility("hidden")));
extern "C" char const _end[] __attribute__((visibility("hidden")));

namespace patpat::crash {
namespace {

constexpr std::array<char const*, StepCount> kNames{"swing", "squash", "hand", "sound", "network"};
constexpr std::array                         kSignals{SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGTRAP};

std::array<std::atomic<int>, StepCount> gThreads{}; // the thread in each step
std::array<bool, StepCount>             gBlocked{};
std::atomic<std::int64_t>               gTapped{0};
std::atomic<bool>                       gRecorded{false};
std::string                             gReport;
char                                    gPath[512] = "";
struct sigaction                        gPrevious[NSIG];

std::int64_t seconds() {
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return time.tv_sec;
}

// Reads memory that may not be there.
bool read(std::uintptr_t from, void* to, std::size_t size) {
    iovec local{to, size}, remote{reinterpret_cast<void*>(from), size};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
}

// "game+1a2b3c", "patpat+1a2b", or just the address
int describe(char* text, std::size_t size, std::uintptr_t address) {
    auto const own = reinterpret_cast<std::uintptr_t>(__ehdr_start);
    if (game::isGameCode(address)) {
        return std::snprintf(text, size, " game+%zx", static_cast<std::size_t>(address - game::libraryBase()));
    }
    if (address >= own && address < reinterpret_cast<std::uintptr_t>(_end)) {
        return std::snprintf(text, size, " patpat+%zx", static_cast<std::size_t>(address - own));
    }
    return std::snprintf(text, size, " %zx", static_cast<std::size_t>(address));
}

void record(int signal, siginfo_t const* info, void const* context) {
    char const* step   = nullptr;
    int const   thread = gettid();
    for (int i = 0; i < StepCount; ++i) {
        if (gThreads[i] == thread) {
            step = kNames[i];
        }
    }
    if (step == nullptr) {
        if (gTapped == 0 || seconds() - gTapped > 3) {
            return;
        }
        step = "other";
    }
    if (gRecorded.exchange(true)) {
        return;
    }
    char text[512];
    int  length = std::snprintf(
        text, sizeof(text), "%s|%s|signal %d at %zx:", PATPAT_VERSION, step, signal,
        reinterpret_cast<std::size_t>(info->si_addr)
    );
    auto const& cpu   = static_cast<ucontext_t const*>(context)->uc_mcontext;
    auto        add   = [&](std::uintptr_t address) {
        if (length < static_cast<int>(sizeof(text)) - 32) {
            length += describe(text + length, sizeof(text) - length, address);
        }
    };
    add(cpu.pc);
    add(cpu.regs[30]);
    std::uintptr_t frame = cpu.regs[29], pair[2];
    for (int i = 0; i < 8 && frame % 8 == 0 && read(frame, pair, sizeof(pair)) && pair[0] > frame; ++i) {
        add(pair[1]);
        frame = pair[0];
    }
    text[length++] = '\n';
    int const file = open(gPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (file >= 0) {
        (void)!write(file, text, static_cast<std::size_t>(length));
        fsync(file);
        close(file);
    }
}

void onSignal(int signal, siginfo_t* info, void* context) {
    record(signal, info, context);
    auto const& previous = gPrevious[signal];
    if ((previous.sa_flags & SA_SIGINFO) != 0 && previous.sa_sigaction != nullptr) {
        previous.sa_sigaction(signal, info, context);
    } else if (previous.sa_handler != SIG_DFL && previous.sa_handler != SIG_IGN) {
        previous.sa_handler(signal);
    } else {
        // Back in the crashing code it crashes again, now the usual way.
        sigaction(signal, &previous, nullptr);
        if (info->si_code <= 0) {
            raise(signal);
        }
    }
}

} // namespace

void load(std::filesystem::path const& directory) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    auto const path = (directory / "crash.txt").string();
    if (path.size() < sizeof(gPath)) {
        std::memcpy(gPath, path.c_str(), path.size() + 1);
    }
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);) {
        auto const first = line.find('|'), second = line.find('|', first + 1);
        if (first == std::string::npos || second == std::string::npos || line.substr(0, first) != PATPAT_VERSION) {
            continue;
        }
        auto const step = line.substr(first + 1, second - first - 1);
        for (int i = 0; i < StepCount; ++i) {
            gBlocked[i] = gBlocked[i] || step == kNames[i];
        }
        gReport = "crashed in: " + step + ", " + line.substr(second + 1);
    }
}

void watch() {
    static std::atomic<bool> watching{false};
    if (watching.exchange(true)) {
        return;
    }
    struct sigaction action {};
    action.sa_sigaction = onSignal;
    action.sa_flags     = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int signal : kSignals) {
        sigaction(signal, nullptr, &gPrevious[signal]);
        sigaction(signal, &action, nullptr);
    }
}

void tapped() { gTapped = seconds(); }

bool isAllowed(Step step) { return !gBlocked[step]; }

std::string const& report() { return gReport; }

Scope::Scope(Step step) : mStep(step), mBefore(gThreads[step].exchange(gettid())) {}
Scope::~Scope() { gThreads[mStep] = mBefore; }

} // namespace patpat::crash
