#include "event/bus.h"

#include <algorithm>

#include "wml_internal.h"
#include "wmloader/wml_api.h"

namespace wml {

namespace {
std::vector<Subscriber> gSubscribers;
std::uint64_t gOrder = 0;
}  // namespace

int32_t subscribe(std::int32_t eventId, std::int32_t prio, void* fn, void* ctx) {
    if (fn == nullptr) return fail(WML_ERR_INVALID, "wml_subscribe: нулевой указатель функции");
    for (const Subscriber& existing : gSubscribers) {
        if (existing.eventId == eventId && existing.fn == fn && existing.ctx == ctx) {
            return WML_ERR_EXISTS;
        }
    }
    Subscriber subscriber;
    subscriber.eventId = eventId;
    subscriber.prio = prio;
    subscriber.fn = fn;
    subscriber.ctx = ctx;
    subscriber.order = ++gOrder;
    gSubscribers.push_back(subscriber);
    std::stable_sort(gSubscribers.begin(), gSubscribers.end(),
                     [](const Subscriber& a, const Subscriber& b) {
                         if (a.prio != b.prio) return a.prio > b.prio;
                         return a.order < b.order;
                     });
    return WML_OK;
}

int32_t unsubscribe(std::int32_t eventId, void* fn, void* ctx) {
    for (auto it = gSubscribers.begin(); it != gSubscribers.end(); ++it) {
        if (it->eventId == eventId && it->fn == fn && it->ctx == ctx) {
            gSubscribers.erase(it);
            return WML_OK;
        }
    }
    return WML_ERR_INVALID;
}

int32_t dispatch(std::int32_t eventId, void* eventPtr, std::int32_t* outCancelled) {
    if (outCancelled != nullptr) *outCancelled = 0;
    // Копия списка: обработчик может зарегистрировать/снять подписку во время вызова.
    std::vector<Subscriber> snapshot;
    for (const Subscriber& subscriber : gSubscribers) {
        if (subscriber.eventId == eventId) snapshot.push_back(subscriber);
    }
    int32_t handled = 0;
    for (const Subscriber& subscriber : snapshot) {
        if (subscriber.fn == nullptr) continue;
        auto target = reinterpret_cast<void (*)(void*, void*)>(subscriber.fn);
        target(subscriber.ctx, eventPtr);
        ++handled;
    }
    return handled;
}

std::size_t subscriberCount() { return gSubscribers.size(); }

void clearSubscribers() { gSubscribers.clear(); }

}  // namespace wml
