// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Вызов экспорта мода по разобранному плану (§3 отчёта).
//
// Реализация опирается на то, что и в AAPCS64, и в SysV AMD64 целочисленные и
// указательные аргументы заполняют регистры общего назначения по порядку
// объявления, а f32/f64 — регистры FP по порядку объявления. Поэтому вызов
// через «сгруппированный» прототип (сначала все int-слоты, потом все FP-слоты)
// эквивалентен вызову с исходным чередованием, пока слотов каждого класса <= 8.
#include <bit>
#include <cstring>

#include "abi/signature.h"
#include "mod/loader.h"
#include "wml_internal.h"
#include "wmloader/wml_api.h"

namespace wml {

namespace {

using Words = std::uint64_t;
constexpr int kMaxIntSlots = 8;
constexpr int kMaxFpSlots = 8;

using ProtoRet = Words (*)(Words, Words, Words, Words, Words, Words, Words, Words, double,
                           double, double, double, double, double, double, double);
using ProtoF64 = double (*)(Words, Words, Words, Words, Words, Words, Words, Words, double,
                            double, double, double, double, double, double, double);
using ProtoVoid = void (*)(Words, Words, Words, Words, Words, Words, Words, Words, double,
                           double, double, double, double, double, double, double);
// Возврат в двух регистрах (str = {ptr, len}); структура из двух слов <= 16 байт
// возвращается в x0:x1 (arm64) / rax:rdx (x86_64).
struct TwoWords {
    Words first;
    Words second;
};
using ProtoPair = TwoWords (*)(Words, Words, Words, Words, Words, Words, Words, Words, double,
                               double, double, double, double, double, double, double);

}  // namespace

int32_t invokePlanned(void* fn, const CallPlan& plan, const Words* words,
                      std::size_t wordCount, Words outValue[2]) {
    if (fn == nullptr) return fail(WML_ERR_SYMBOL, "нулевой указатель функции");
    if (words == nullptr && wordCount != 0) return fail(WML_ERR_INVALID, "нет массива слотов");
    if (plan.slots.size() != wordCount) {
        return fail(WML_ERR_INTERNAL, "план вызова и число слотов расходятся");
    }
    Words ints[kMaxIntSlots] = {0, 0, 0, 0, 0, 0, 0, 0};
    double fps[kMaxFpSlots] = {0, 0, 0, 0, 0, 0, 0, 0};
    int ni = 0;
    int nf = 0;
    for (std::size_t i = 0; i < wordCount; ++i) {
        char slot = plan.slots[i];
        if (slot == 'I') {
            if (ni >= kMaxIntSlots) {
                return fail(WML_ERR_UNSUPPORTED,
                            "больше 8 целочисленных слотов в вызове — вне контракта M1");
            }
            ints[ni++] = words[i];
        } else {
            if (nf >= kMaxFpSlots) {
                return fail(WML_ERR_UNSUPPORTED, "больше 8 FP-слотов в вызове — вне контракта M1");
            }
            // Для 'f' значение приходит как биты float в младших 32 битах:
            // bit_cast<double> кладёт их именно в младшие 32 бита регистра,
            // а callee читает s0 = младшие 32 бита — совпадает.
            fps[nf++] = std::bit_cast<double>(words[i]);
        }
    }

    switch (plan.ret) {
        case CallPlan::Ret::Void: {
            auto target = reinterpret_cast<ProtoVoid>(fn);
            target(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5], ints[6], ints[7],
                   fps[0], fps[1], fps[2], fps[3], fps[4], fps[5], fps[6], fps[7]);
            if (outValue != nullptr) {
                outValue[0] = 0;
                outValue[1] = 0;
            }
            return WML_OK;
        }
        case CallPlan::Ret::Pair: {
            auto target = reinterpret_cast<ProtoPair>(fn);
            TwoWords result = target(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5],
                                     ints[6], ints[7], fps[0], fps[1], fps[2], fps[3], fps[4],
                                     fps[5], fps[6], fps[7]);
            if (outValue != nullptr) {
                outValue[0] = result.first;
                outValue[1] = result.second;
            }
            return WML_OK;
        }
        case CallPlan::Ret::Float64: {
            auto target = reinterpret_cast<ProtoF64>(fn);
            double result = target(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5],
                                   ints[6], ints[7], fps[0], fps[1], fps[2], fps[3], fps[4],
                                   fps[5], fps[6], fps[7]);
            if (outValue != nullptr) {
                outValue[0] = std::bit_cast<Words>(result);
                outValue[1] = 0;
            }
            return WML_OK;
        }
        case CallPlan::Ret::Int:
        case CallPlan::Ret::Float32: {
            // f32-результат приходит в s0 = младшие 32 бита регистра.
            auto target = reinterpret_cast<ProtoRet>(fn);
            Words result = target(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5],
                                  ints[6], ints[7], fps[0], fps[1], fps[2], fps[3], fps[4],
                                  fps[5], fps[6], fps[7]);
            if (outValue != nullptr) {
                outValue[0] = result;
                outValue[1] = 0;
            }
            return WML_OK;
        }
        case CallPlan::Ret::Sret: {
            // Агрегатный возврат: ABI-тип функции — void, результат уже пишется
            // в буфер, переданный первым слотом.
            auto target = reinterpret_cast<ProtoVoid>(fn);
            target(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5], ints[6], ints[7],
                   fps[0], fps[1], fps[2], fps[3], fps[4], fps[5], fps[6], fps[7]);
            if (outValue != nullptr) {
                outValue[0] = 0;
                outValue[1] = 0;
            }
            return WML_OK;
        }
        case CallPlan::Ret::Unsupported:
            break;
    }
    return fail(WML_ERR_INTERNAL, "план вызова с неподдерживаемым возвратом");
}

}  // namespace wml
