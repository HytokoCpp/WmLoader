// Реестр обработчиков событий (контракт 1.0: регистрация из кода мода через
// мост). Порядок вызова — по убыванию prio, при равенстве — по порядку регистрации.
#pragma once

#include <cstdint>
#include <vector>

namespace wml {

struct Subscriber {
    std::int32_t eventId = 0;
    std::int32_t prio = 0;
    void* fn = nullptr;
    void* ctx = nullptr;
    std::uint64_t order = 0;
};

int32_t subscribe(std::int32_t eventId, std::int32_t prio, void* fn, void* ctx);
int32_t unsubscribe(std::int32_t eventId, void* fn, void* ctx);
int32_t dispatch(std::int32_t eventId, void* eventPtr, std::int32_t* outCancelled);
std::size_t subscriberCount();
void clearSubscribers();

}  // namespace wml
