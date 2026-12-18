// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
// Изоляция падений мода.
//
// Требование: падение внутри кода мода (segfault, abort/assert, деление на ноль,
// переполнение стека) не должно ронять игру. Границы, которые оборачиваются:
//   * wm_init / wm_unload,
//   * конструкторы экземпляров (wm_new),
//   * обработчики событий,
//   * любой вызов экспорта мода через wml_call.
//
// Механика: на время вызова ставится sigsetjmp; обработчик SIGSEGV/SIGBUS/
// SIGFPE/SIGILL/SIGTRAP/SIGABRT делает siglongjmp назад. После срабатывания мод
// помечается выключенным и больше не вызывается, а в кольцо уходит FAULT.
//
// Ограничения (осознанные): память мода могла быть уже испорчена, поэтому
// «вылеченный» процесс живёт до ближайшей перезагрузки набора; сторожевой стек
// (sigaltstack) спасает от переполнения стека в главном потоке.
#pragma once

#include <setjmp.h>

#include <cstdint>

#include <cstdint>
#include <string>

namespace wml {

// Коды FAULT.
enum FaultCode : std::int32_t {
    kFaultNone = 0,
    kFaultSignal = 1,
    kFaultDisabled = 2,
    kFaultInit = 3,
    kFaultUnload = 4,
    kFaultHandler = 5,
    kFaultCall = 6,
};

// Устанавливает обработчики сигналов (идемпотентно, вызывается один раз).
void installFaultHandlers();

// Кадр сторожа. `buffer` указывает на sigjmp_buf потока.
struct GuardFrame {
    void* buffer = nullptr;
};

// Подготовка кадра: обработчики, резервный стек, резервирование слота.
void guardPrepare(GuardFrame& frame);
void guardDone(GuardFrame& frame);

// ВАЖНО: sigsetjmp обязан раскрываться в кадре вызывающего — иначе к моменту
// сигнала сохранённый контекст уже мёртв (и longjmp разрушает стек).
// Возвращает 0 при обычном входе и номер сигнала, если вызов упал:
//
//     GuardFrame frame;
//     int32_t signal = WML_GUARD_ENTER(frame);
//     if (signal == 0) riskyCall();
//     guardDone(frame);
#define WML_GUARD_ENTER(frame) \
    (::wml::guardPrepare(frame), sigsetjmp(*static_cast<sigjmp_buf*>((frame).buffer), 1))

// Истина, если текущий поток сейчас внутри кода мода (сторож активен).
bool faultsActive();

// Имя сигнала для журнала.
const char* signalName(int32_t signal);
// Имя с уточнением: если падение похоже на переполнение стека (адрес вблизи
// кадра сторожа), возвращает «переполнение стека». На arm64 macOS переполнение
// приходит и как SIGSEGV, и как SIGBUS — поэтому различаем по адресу.
const char* failureName(int32_t signal, const void* faultAddress, const void* frameAddress);
// Адрес последнего пойманного падения (0 — неизвестен).
std::uintptr_t lastFaultAddress();

}  // namespace wml
