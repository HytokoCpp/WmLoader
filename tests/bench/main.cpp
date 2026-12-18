// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Стенд загрузчика: только C++ и C-API ядра, без окна, без Java-клиента.
//
//   wmlo_bench --mods <dir> [--mods10 <dir>] [--iterations N] [--tsv <file>] [--markdown <file>]
//
// Что меряем (каждое число — среднее и p99 по N итерациям, по умолчанию 100 000):
//   ring_publish_<N>b   — запись в кольцо J2N, нс на запись (payload 1/64/1024 Б);
//   ring_pump           — вычитка J2N через wml_pump, нс на запись;
//   dispatch_<k>        — вызов обработчиков одного события, к подписчиков = 1/4/16;
//   call_mod            — вызов функции мода через wml_call по разобранной сигнатуре;
//   query               — чтение из снимка мира через wml_query;
//   load_<n>_mods       — полный цикл «проверка меты + dlopen + wm_init» для n модов, мс.

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <wmloader/wml_api.h>

namespace {

struct Sample {
    std::vector<std::uint64_t> nanos;
    explicit Sample(std::size_t reserve_bytes) { nanos.reserve(reserve_bytes); }
    void add(std::uint64_t value) { nanos.push_back(value); }
    double average() const {
        if (nanos.empty()) return 0.0;
        double sum = 0.0;
        for (std::uint64_t value : nanos) sum += static_cast<double>(value);
        return sum / static_cast<double>(nanos.size());
    }
    std::uint64_t percentile(double p) const {
        if (nanos.empty()) return 0;
        std::vector<std::uint64_t> sorted = nanos;
        std::sort(sorted.begin(), sorted.end());
        const std::size_t index = static_cast<std::size_t>(p * static_cast<double>(sorted.size() - 1));
        return sorted[index];
    }
    std::uint64_t p50() const { return percentile(0.50); }
    std::uint64_t p99() const { return percentile(0.99); }
};

int countSubdirs(const std::string& path) {
    DIR* dir = ::opendir(path.c_str());
    if (dir == nullptr) return 0;
    int count = 0;
    while (struct dirent* entry = ::readdir(dir)) {
        if (entry->d_name[0] == '.') continue;
        struct stat info {};
        if (::stat((path + "/" + entry->d_name).c_str(), &info) == 0 && S_ISDIR(info.st_mode)) {
            ++count;
        }
    }
    ::closedir(dir);
    return count;
}

std::uint64_t nowNanos() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

std::string machineName() {
    struct utsname info {};
    if (::uname(&info) != 0) return "unknown";
    return std::string(info.sysname) + " " + info.machine;
}

std::string cpuName() {
    FILE* pipe = ::popen("sysctl -n machdep.cpu.brand_string 2>/dev/null || "
                         "grep -m1 'model name' /proc/cpuinfo 2>/dev/null | cut -d: -f2",
                         "r");
    if (pipe == nullptr) return "unknown";
    char buffer[256] = {0};
    std::string out;
    if (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) out = buffer;
    ::pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out.empty() ? "unknown" : out;
}

struct Row {
    std::string name;
    std::string unit;
    double average = 0.0;
    std::uint64_t p50 = 0;
    std::uint64_t p99 = 0;
    std::string note;
};

std::vector<Row> rows;

void record(const std::string& name, const std::string& unit, const Sample& sample,
            const std::string& note = "") {
    Row row;
    row.name = name;
    row.unit = unit;
    row.average = sample.average();
    row.p50 = sample.p50();
    row.p99 = sample.p99();
    row.note = note;
    rows.push_back(row);
    std::printf("%-26s %8.1f %s (p50 %" PRIu64 ", p99 %" PRIu64 ") %s\n", name.c_str(),
                row.average, unit.c_str(), row.p50, row.p99, note.c_str());
}

void noopHandler(void* context, void* event) {
    // Обработчик-пустышка: мерим накладные расходы диспетчеризации, не полезную работу.
    volatile int* counter = static_cast<volatile int*>(context);
    if (counter != nullptr) *counter += (event != nullptr) ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string modsDir;
    std::string modsTenDir;
    std::string tsvPath;
    std::string markdownPath;
    int iterations = 100000;
    int loadIterations = 20;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasNext = i + 1 < argc;
        if (arg == "--mods" && hasNext) modsDir = argv[++i];
        else if (arg == "--mods10" && hasNext) modsTenDir = argv[++i];
        else if (arg == "--tsv" && hasNext) tsvPath = argv[++i];
        else if (arg == "--markdown" && hasNext) markdownPath = argv[++i];
        else if (arg == "--iterations" && hasNext) iterations = std::atoi(argv[++i]);
        else if (arg == "--load-iterations" && hasNext) loadIterations = std::atoi(argv[++i]);
        else {
            std::printf("usage: wmlo_bench --mods <dir> [--mods10 <dir>] [--iterations N]"
                        " [--tsv <file>] [--markdown <file>]\n");
            return arg == "--help" ? 0 : 2;
        }
    }

    const std::string machine = machineName();
    const std::string cpu = cpuName();
    std::printf("wmlo_bench: abi=%d ringLayout=%d metaFormat=%d\n", WML_ABI_VERSION,
                WML_RING_LAYOUT_VERSION, WML_META_FORMAT_VERSION);
    std::printf("машина: %s, %s, build %s\n", machine.c_str(), cpu.c_str(), wml_build_id());

    std::int64_t address = 0;
    std::int64_t totalBytes = 0;
    auto freshRing = [&]() {
        wml_ring_destroy();
        if (wml_ring_create(0, &address, &totalBytes) != WML_OK) {
            std::printf("FAIL wml_ring_create: %s\n", wml_last_error());
            return false;
        }
        return true;
    };
    if (!freshRing()) return 1;

    // ── запись в кольцо ──
    // Пишем пачками и делим на число записей: одна запись (~40 нс) короче разрешения
    // таймера, поэтому одиночные замеры дают шум, а не число.
    for (const int payload : {1, 64, 1024}) {
        std::vector<std::uint8_t> data(static_cast<std::size_t>(payload), 0x5A);
        const int batch = 256;
        Sample sample(static_cast<std::size_t>(iterations / batch + 1));
        std::int64_t seq = 0;
        int backpressure = 0;
        int done = 0;
        while (done < iterations) {
            const int inBatch = std::min(batch, iterations - done);
            bool stalled = false;
            const std::uint64_t begin = nowNanos();
            for (int i = 0; i < inBatch; ++i) {
                if (wml_publish(WML_KIND_LOG, data.data(), payload, &seq) == WML_ERR_BACKPRESSURE) {
                    ++backpressure;
                    stalled = true;
                    std::int64_t drained = 0;
                    wml_pump(0, &drained);
                }
            }
            const std::uint64_t elapsed = nowNanos() - begin;
            // Пачку с переполнением не учитываем: в ней время ушло на вычитку кольца.
            if (!stalled) sample.add(elapsed / static_cast<std::uint64_t>(inBatch));
            done += inBatch;
        }
        record("ring_publish_" + std::to_string(payload) + "b", "ns/запись", sample,
               backpressure > 0 ? "backpressure=" + std::to_string(backpressure) : "");
    }

    // ── вычитка через pump ──
    {
        const int payload = 64;
        const int batch = 4096;
        std::vector<std::uint8_t> data(static_cast<std::size_t>(payload), 0x33);
        Sample sample(static_cast<std::size_t>(iterations));
        int processed = 0;
        std::int64_t seq = 0;
        while (processed < iterations) {
            int published = 0;
            for (int i = 0; i < batch && processed + published < iterations; ++i) {
                if (wml_publish(WML_KIND_LOG, data.data(), payload, &seq) == WML_OK) ++published;
            }
            std::int64_t drained = 0;
            const std::uint64_t begin = nowNanos();
            const int32_t rc = wml_pump(0, &drained);
            const std::uint64_t elapsed = nowNanos() - begin;
            if (rc != WML_OK || drained <= 0) break;
            const std::uint64_t perRecord = elapsed / static_cast<std::uint64_t>(drained);
            for (std::int64_t i = 0; i < drained; ++i) sample.add(perRecord);
            processed += static_cast<int>(drained);
        }
        record("ring_pump", "ns/запись", sample, "payload 64 Б");
    }

    // ── диспетчеризация события ──
    if (!freshRing()) return 1;   // кольцо после publish-секции заполнено
    for (const int subscribers : {1, 4, 16}) {
        volatile int counter = 0;
        const int eventId = 9000 + subscribers;
        for (int i = 0; i < subscribers; ++i) {
            wml_subscribe(eventId, i, reinterpret_cast<void*>(&noopHandler),
                          const_cast<int*>(&counter));
        }
        std::int64_t payload = 42;
        std::int32_t cancelled = 0;
        Sample sample(static_cast<std::size_t>(iterations));
        for (int i = 0; i < iterations; ++i) {
            const std::uint64_t begin = nowNanos();
            wml_dispatch(eventId, &payload, &cancelled);
            sample.add(nowNanos() - begin);
        }
        record("dispatch_" + std::to_string(subscribers), "ns/событие", sample,
               "подписчиков=" + std::to_string(subscribers));
        for (int i = 0; i < subscribers; ++i) {
            wml_unsubscribe(eventId, reinterpret_cast<void*>(&noopHandler),
                            const_cast<int*>(&counter));
        }
    }

    // ── вызов функции мода и чтение снимка ──
    if (!freshRing()) return 1;
    if (!modsDir.empty()) {
        if (wml_load_all(modsDir.c_str(), nullptr, WML_LOAD_VERIFY) != WML_OK) {
            std::printf("NOTE wml_load_all(%s): %s\n", modsDir.c_str(), wml_last_error());
        } else {
            struct Small {
                std::int32_t a;
                std::int32_t b;
            } small{20, 22};
            std::int64_t args[1] = {reinterpret_cast<std::int64_t>(&small)};
            std::int64_t value = 0;
            Sample callSample(static_cast<std::size_t>(iterations));
            int32_t rc = WML_OK;
            for (int i = 0; i < iterations; ++i) {
                const std::uint64_t begin = nowNanos();
                rc = wml_call("wm$org.wmlo.probe$Probe$sumSmall", "(Small) -> i32", args, 1,
                              &value, nullptr, 0);
                callSample.add(nowNanos() - begin);
                if (rc != WML_OK) break;
            }
            if (rc == WML_OK) {
                record("call_mod", "ns/вызов", callSample,
                       "sumSmall(" + std::to_string(value) + ")");
            } else {
                std::printf("NOTE call_mod пропущен: %s\n", wml_last_error());
            }

            std::int64_t snapshot = 0;
            Sample querySample(static_cast<std::size_t>(iterations));
            rc = WML_OK;
            for (int i = 0; i < iterations; ++i) {
                const std::uint64_t begin = nowNanos();
                rc = wml_query(1, &snapshot);
                querySample.add(nowNanos() - begin);
                if (rc != WML_OK) break;
            }
            if (rc == WML_OK) {
                record("query", "ns/чтение", querySample, "снимок мира");
            } else {
                std::printf("NOTE query пропущен: rc=%d (%s) — нужен Java-паблишер снимка\n",
                            static_cast<int>(rc), wml_last_error());
            }
            wml_unload_all();
        }
    }

    // ── загрузка набора модов из кэша ──
    if (!modsTenDir.empty()) {
        Sample loadSample(static_cast<std::size_t>(loadIterations));
        int loaded = 0;
        wml_unload_all();
        for (int i = 0; i < loadIterations; ++i) {
            const std::uint64_t begin = nowNanos();
            const int32_t rc = wml_load_all(modsTenDir.c_str(), nullptr, WML_LOAD_VERIFY);
            const std::uint64_t elapsed = nowNanos() - begin;
            if (rc == WML_OK && loaded == 0) loaded = static_cast<int>(wml_mod_count());
            if (rc != WML_OK) {
                std::printf("NOTE load_all(%s): %s\n", modsTenDir.c_str(), wml_last_error());
                break;
            }
            loadSample.add(elapsed / 1000000ull);   // мс
            wml_unload_all();
        }
        if (!loadSample.nanos.empty()) {
            const int mods = countSubdirs(modsTenDir);
            record("load_" + std::to_string(mods > 0 ? mods : loaded) + "_mods", "мс", loadSample,
                   "проверка меты + dlopen + wm_init, из кэша; реестр знает " +
                       std::to_string(loaded));
        }
    }

    wml_ring_destroy();

    // ── вывод: TSV и markdown ──
    if (!tsvPath.empty()) {
        if (FILE* file = std::fopen(tsvPath.c_str(), "w")) {
            std::fprintf(file, "# machine\t%s\n# cpu\t%s\n# build\t%s\n# abi\t%d\n"
                               "# iterations\t%d\n",
                         machine.c_str(), cpu.c_str(), wml_build_id(), WML_ABI_VERSION,
                         iterations);
            std::fprintf(file, "metric\tunit\taverage\tp50\tp99\tnote\n");
            for (const Row& row : rows) {
                std::fprintf(file, "%s\t%s\t%.2f\t%" PRIu64 "\t%" PRIu64 "\t%s\n",
                             row.name.c_str(), row.unit.c_str(), row.average, row.p50, row.p99,
                             row.note.c_str());
            }
            std::fclose(file);
            std::printf("TSV: %s\n", tsvPath.c_str());
        }
    }
    if (!markdownPath.empty()) {
        if (FILE* file = std::fopen(markdownPath.c_str(), "w")) {
            std::fprintf(file, "| метрика | единица | среднее | p50 | p99 | условия |\n");
            std::fprintf(file, "|---|---|---|---|---|---|\n");
            for (const Row& row : rows) {
                std::fprintf(file, "| `%s` | %s | %.1f | %" PRIu64 " | %" PRIu64 " | %s |\n",
                             row.name.c_str(), row.unit.c_str(), row.average, row.p50, row.p99,
                             row.note.c_str());
            }
            std::fclose(file);
            std::printf("markdown: %s\n", markdownPath.c_str());
        }
    }
    return rows.empty() ? 1 : 0;
}
