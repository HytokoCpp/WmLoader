// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Реестр обработчиков событий (контракт 1.0: регистрация из кода мода через
// мост). Порядок вызова — по убыванию prio, при равенстве — по порядку регистрации.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wml {

struct Subscriber {
    std::int32_t eventId = 0;
    std::int32_t prio = 0;
    void* fn = nullptr;
    void* ctx = nullptr;
    const void* owner = nullptr;  // мод, который зарегистрировал (для выгрузки)
    std::uint64_t order = 0;
};

// Владелец, который проставляется подпискам, созданным во время вызова мода
// (wm_init / on load). Нужен, чтобы при выгрузке снять только его обработчики.
void setCurrentOwner(const void* owner);
// То же, но под явным именем (используется при привязке событий ядром).
void setSubscriptionOwner(const void* owner);
void clearSubscribersOwnedBy(const void* owner);

int32_t subscribe(std::int32_t eventId, std::int32_t prio, void* fn, void* ctx);
int32_t unsubscribe(std::int32_t eventId, void* fn, void* ctx);
// cancelFieldOffset >= 0 — после каждого обработчика ядро читает i32 по этому
// смещению; ненулевое значение прерывает цепочку (семантика @cancel).
int32_t dispatch(std::int32_t eventId, void* eventPtr, std::int32_t* outCancelled,
                 std::int64_t cancelFieldOffset = -1, bool stopOnCancel = false);
// Какой тип значения несёт событие с этим номером (имя типа из .wmMeta).
int32_t registerEventType(std::int32_t eventId, const std::string& typeFqn);
const std::string* eventTypeFqn(std::int32_t eventId);
// Хук: ядро узнаёт, что обработчик мода упал (signal), чтобы выключить мод
// и отправить FAULT в кольцо.
void setFaultHook(void (*hook)(const void* owner, std::int32_t signal, std::int32_t eventId));

std::size_t subscriberCount();
void clearSubscribers();

}  // namespace wml
