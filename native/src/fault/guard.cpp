// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
#include "fault/guard.h"

#include <csignal>
#include <cstdint>
#include <csetjmp>
#include <cstdlib>
#include <cstring>
#include <new>

#include "wml_internal.h"

namespace wml {

namespace {

constexpr int kMaxFrames = 8;

// Один кадр на поток: сторож не вложенный (вызов мода внутри вызова мода не
// случается), но массив на всякий случай.
struct ThreadFrames {
    sigjmp_buf buffers[kMaxFrames];
    int depth = 0;
    int activeSignal = 0;
};

thread_local ThreadFrames gFrames;
bool gInstalled = false;
// Адрес, на котором упали: нужен, чтобы отличить переполнение стека от прочих
// SIGSEGV/SIGBUS (на arm64 macOS переполнение приходит и тем, и другим).
thread_local std::uintptr_t gFaultAddress = 0;

// Индексы для сохранённых обработчиков.
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGABRT};
constexpr int kSignalCount = static_cast<int>(sizeof(kSignals) / sizeof(kSignals[0]));
struct sigaction gOld[kSignalCount];
bool gOldValid[kSignalCount] = {false, false, false, false, false, false};

int signalIndex(int signal) {
    for (int i = 0; i < kSignalCount; ++i) {
        if (kSignals[i] == signal) return i;
    }
    return -1;
}

// ВАЖНО: вне кода мода мы обязаны передать сигнал дальше по цепочке. В процессе
// JVM (HotSpot) SIGSEGV/SIGBUS используются для implicit null checks и safepoint
// поллинга — если просто подменить обработчик, клиент падает на первой же
// проверке. Поэтому старый обработчик сохраняется и вызывается, когда сторожа
// нет; если старый был SA_SIGINFO — передаём ему siginfo/ucontext.
void forwardToPrevious(int signal, siginfo_t* info, void* ucontext) {
#if defined(WML_FAULT_CHAIN) && WML_FAULT_CHAIN == 0
    // Диагностическая сборка: цепочка выключена (так вело себя ядро до фикса —
    // чужие обработчики, включая JVM, затирались).
    std::signal(signal, SIG_DFL);
    std::raise(signal);
    return;
#endif
    int index = signalIndex(signal);
    if (index < 0) return;
    const struct sigaction& previous = gOld[index];
    if (!gOldValid[index]) {
        std::signal(signal, SIG_DFL);
        std::raise(signal);
        return;
    }
    if ((previous.sa_flags & SA_SIGINFO) != 0 && previous.sa_sigaction != nullptr) {
        previous.sa_sigaction(signal, info, ucontext);
        return;
    }
    if (previous.sa_handler == SIG_IGN) return;
    if (previous.sa_handler == SIG_DFL || previous.sa_handler == nullptr) {
        // Возвращаем поведение по умолчанию и повторяем сигнал.
        struct sigaction restore = previous;
        sigaction(signal, &restore, nullptr);
        std::raise(signal);
        return;
    }
    previous.sa_handler(signal);
}

void faultHandler(int signal, siginfo_t* info, void* ucontext) {
    if (gFrames.depth > 0) {
        gFrames.activeSignal = signal;
        gFaultAddress = info != nullptr ? reinterpret_cast<std::uintptr_t>(info->si_addr) : 0;
        siglongjmp(gFrames.buffers[gFrames.depth - 1], signal);
    }
    forwardToPrevious(signal, info, ucontext);
}

// Переполнение стека ловится только на отдельном стеке: обработчик SIGSEGV при
// исчерпанном стеке иначе сам не сможет выполниться.
void ensureAltStack() {
    static thread_local char altStack[SIGSTKSZ * 4];
    static thread_local bool installed = false;
    if (installed) return;
    stack_t stack;
    std::memset(&stack, 0, sizeof stack);
    stack.ss_sp = altStack;
    stack.ss_size = sizeof altStack;
    if (sigaltstack(&stack, nullptr) == 0) installed = true;
}

void installOne(int signal) {
    int index = signalIndex(signal);
    if (index < 0) return;
    struct sigaction action;
    std::memset(&action, 0, sizeof action);
    action.sa_sigaction = faultHandler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    gOldValid[index] = sigaction(signal, &action, &gOld[index]) == 0;
}

}  // namespace

void installFaultHandlers() {
    if (gInstalled) return;
    gInstalled = true;
    for (int i = 0; i < kSignalCount; ++i) installOne(kSignals[i]);
}

void guardPrepare(GuardFrame& frame) {
    installFaultHandlers();
    ensureAltStack();
    if (gFrames.depth >= kMaxFrames) {
        frame.buffer = nullptr;  // слишком глубоко — работаем без сторожа
        return;
    }
    frame.buffer = &gFrames.buffers[gFrames.depth];
    gFrames.depth += 1;
    gFrames.activeSignal = 0;
}

void guardDone(GuardFrame& frame) {
    (void)frame;
    if (gFrames.depth > 0) gFrames.depth -= 1;
    gFrames.activeSignal = 0;
}

bool faultsActive() { return gFrames.depth > 0; }

std::uintptr_t lastFaultAddress() { return gFaultAddress; }

const char* failureName(int32_t signal, const void* faultAddress, const void* frameAddress) {
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(faultAddress);
    const std::uintptr_t frame = reinterpret_cast<std::uintptr_t>(frameAddress);
    // Переполнение стека: адрес падения рядом с кадром сторожа (в пределах
    // нескольких МиБ ниже него) либо нулевой рядом со стеком.
    constexpr std::uintptr_t kWindow = 8u * 1024u * 1024u;
    if (frame != 0 && address + kWindow >= frame && address <= frame + (64u * 1024u)) {
        return "переполнение стека";
    }
    return signalName(signal);
}

const char* signalName(int32_t signal) {
    switch (signal) {
        case SIGSEGV: return "SIGSEGV (некорректный доступ к памяти)";
        case SIGBUS: return "SIGBUS (некорректный адрес)";
        case SIGFPE: return "SIGFPE (арифметическая ошибка)";
        case SIGILL: return "SIGILL (нелегальная инструкция)";
        case SIGTRAP: return "SIGTRAP (ловушка)";
        case SIGABRT: return "SIGABRT (assert/abort в моде)";
        default: return "неизвестный сигнал";
    }
}

}  // namespace wml
