// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "event/bus.h"

#include <set>

#include "fault/guard.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "wml_internal.h"
#include "wmloader/wml_api.h"

namespace wml {

namespace {
std::vector<Subscriber> gSubscribers;
std::uint64_t gOrder = 0;
const void* gCurrentOwner = nullptr;
void (*gFaultHook)(const void*, std::int32_t, std::int32_t) = nullptr;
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
    subscriber.owner = gCurrentOwner;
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

int32_t dispatch(std::int32_t eventId, void* eventPtr, std::int32_t* outCancelled,
                 std::int64_t cancelFieldOffset, bool stopOnCancel) {
    if (outCancelled != nullptr) *outCancelled = 0;
    // Копия списка: обработчик может зарегистрировать/снять подписку во время вызова.
    std::vector<Subscriber> snapshot;
    for (const Subscriber& subscriber : gSubscribers) {
        if (subscriber.eventId == eventId) snapshot.push_back(subscriber);
    }
    int32_t handled = 0;
    std::set<const void*> failedOwners;
    for (const Subscriber& subscriber : snapshot) {
        if (subscriber.fn == nullptr) continue;
        if (subscriber.owner != nullptr && failedOwners.count(subscriber.owner) != 0) continue;
        auto target = reinterpret_cast<void (*)(void*, void*)>(subscriber.fn);
        GuardFrame frame;
        int32_t signal = WML_GUARD_ENTER(frame);
        if (signal == 0) {
            target(subscriber.ctx, eventPtr);
        }
        guardDone(frame);
        if (signal != 0) {
            // Обработчик упал: мод выключается, цепочка идёт дальше без него.
            if (subscriber.owner != nullptr) failedOwners.insert(subscriber.owner);
            if (gFaultHook != nullptr) gFaultHook(subscriber.owner, signal, eventId);
            continue;
        }
        ++handled;
        if (stopOnCancel && eventPtr != nullptr && cancelFieldOffset >= 0) {
            std::int32_t flag = 0;
            std::memcpy(&flag, static_cast<std::uint8_t*>(eventPtr) + cancelFieldOffset, 4);
            if (flag != 0) {
                if (outCancelled != nullptr) *outCancelled = 1;
                break;
            }
        }
    }
    return handled;
}

std::size_t subscriberCount() { return gSubscribers.size(); }

namespace {
std::map<std::int32_t, std::string> gEventTypes;
}  // namespace

int32_t registerEventType(std::int32_t eventId, const std::string& typeFqn) {
    if (eventId <= 0 || typeFqn.empty()) return WML_ERR_INVALID;
    auto found = gEventTypes.find(eventId);
    if (found != gEventTypes.end() && found->second != typeFqn) {
        return fail(WML_ERR_EXISTS, "для события " + std::to_string(eventId) +
                                        " уже объявлен тип " + found->second);
    }
    gEventTypes[eventId] = typeFqn;
    return WML_OK;
}

const std::string* eventTypeFqn(std::int32_t eventId) {
    auto found = gEventTypes.find(eventId);
    return found == gEventTypes.end() ? nullptr : &found->second;
}

void clearSubscribers() { gSubscribers.clear(); }

void setCurrentOwner(const void* owner) { gCurrentOwner = owner; }

void setSubscriptionOwner(const void* owner) { gCurrentOwner = owner; }

void setFaultHook(void (*hook)(const void*, std::int32_t, std::int32_t)) { gFaultHook = hook; }

void clearSubscribersOwnedBy(const void* owner) {
    for (auto it = gSubscribers.begin(); it != gSubscribers.end();) {
        if (it->owner == owner) {
            it = gSubscribers.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace wml
