// WmLoader native core — публичный C-API (единственный заголовок, который нужен
// Java-стороне и тест-харнессу). Всё остальное в native/src — внутреннее.
//
// Правила контракта:
//  * только C, POD-структуры, никакого C++ в заголовке;
//  * все строки наружу — UTF-8, NUL-терминированные; все строки внутрь — тоже;
//  * имена функций и структур не совпадают (C: один namespace для typedef)
//  * функция возвращает int32_t: 0 = WML_OK, отрицательное = код ошибки;
//  * подробности последней ошибки — wml_last_error() (живёт до следующего вызова
//    на этом потоке);
//  * объект, возвращаемый указателем (wml_last_error, wml_build_id), принадлежит
//    ядру и не освобождается вызывающим;
//  * ядро не создаёт потоков; ring buffer — SPSC, publish/pump вызываются с
//    игрового потока;
//  * ABI версионируется WML_ABI_VERSION: при расхождении Java обязана отказаться
//    от работы, а не «попробовать».

#ifndef WMLOADER_WML_API_H
#define WMLOADER_WML_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ── версии ───────────────────────────────────────────────────────────────
// WML_ABI_VERSION меняется при любом изменении сигнатур/структур ниже.
// WML_RING_LAYOUT_VERSION меняется при изменении раскладки блока кольца.
#define WML_ABI_VERSION 1
#define WML_RING_LAYOUT_VERSION 1
#define WML_META_FORMAT_VERSION 2 /* WMTA/2 */

// ── коды возврата ────────────────────────────────────────────────────────
#define WML_OK 0
#define WML_ERR_INVALID (-1)     /* плохие аргументы / неверный размер буфера   */
#define WML_ERR_BACKPRESSURE (-2) /* кольцо полно, запись не поставлена          */
#define WML_ERR_UNKNOWN_DESC (-3) /* неизвестный descId команды                  */
#define WML_ERR_MOD_NOT_LOADED (-4)
#define WML_ERR_TIMEOUT (-5)
#define WML_ERR_UNSUPPORTED (-6) /* тип значения вне контракта M1 (см. §3)      */
#define WML_ERR_TOO_LARGE (-7)   /* запись больше maxRecord                     */
#define WML_ERR_NO_RING (-8)     /* кольцо не создано                           */
#define WML_ERR_EXISTS (-9)      /* кольцо уже создано / мод уже загружен       */
#define WML_ERR_SYMBOL (-10)     /* dlsym не нашёл символ                       */
#define WML_ERR_IO (-11)
#define WML_ERR_META (-12)  /* .wmMeta не разобран / не сошёлся trailer     */
#define WML_ERR_ABI (-13)   /* abi_hash / binary_hash / target не сошлись   */
#define WML_ERR_BUILD (-14) /* wrkmine build вернул ошибку                  */
#define WML_ERR_DEPENDENCY (-15)
#define WML_ERR_STATE (-16) /* вызов не в том состоянии                     */
#define WML_ERR_INTERNAL (-17)

// ── виды записей кольца (kind в заголовке записи) ────────────────────────
// JVM → нативно (0x0001..0x00FF)
#define WML_KIND_HELLO 0x0001
#define WML_KIND_CALL 0x0002
#define WML_KIND_EVENT 0x0003
#define WML_KIND_TICK 0x0004
#define WML_KIND_LOG 0x0005
#define WML_KIND_SHUTDOWN 0x0006
// нативно → JVM (0x0100..0x01FF)
#define WML_KIND_REPLY 0x0100
#define WML_KIND_EVENT_RESULT 0x0101
#define WML_KIND_NLOG 0x0102
#define WML_KIND_METRIC 0x0103
#define WML_KIND_FAULT 0x0104
// служебный
#define WML_KIND_PAD 0xFFFF

// ── флаги wml_load_all ───────────────────────────────────────────────────
#define WML_LOAD_VERIFY 0x1   /* сверять abi_hash/binary_hash/trailer      */
#define WML_LOAD_BUILD 0x2    /* собирать моды из исходников через wrkmine */
#define WML_LOAD_EMIT_LLVM 0x4 /* --emit-llvm при сборке                    */
#define WML_LOAD_DEBUG 0x8    /* -g при сборке                              */

// ── статусы мода в реестре ───────────────────────────────────────────────
#define WML_MOD_LOADED 0
#define WML_MOD_SKIPPED 1    /* не мод / не собран / отключён              */
#define WML_MOD_FAILED 2     /* был, но не загрузился (причина в reason)   */
#define WML_MOD_UNLOADED 3

#pragma pack(push, 8)

// Сводка по .wmMeta — то, что нужно Java-стороне и тестам без парсера.
typedef struct wml_meta_info {
    int32_t format_version; /* 2 = WMTA/2                                  */
    int32_t compiler_hi;
    int32_t compiler_lo;
    uint32_t flags;
    uint32_t hash_algorithm; /* 1 = BLAKE3                              */
    int64_t file_bytes;
    int32_t type_count;
    int32_t func_count;
    int32_t event_count;
    int32_t vtable_count;
    int32_t const_count;
    int32_t requires_count;
    int32_t resolved_count;
    int32_t trailer_matches_abi; /* 1 — trailer == abiHash                  */
    char target[96];
    char library[192];
    char package[160];
    char version[64];
    char abi_hash[65];    /* hex, 64 символа + NUL                       */
    char binary_hash[65];
} wml_meta_info;

// Запись реестра модов.
typedef struct wml_mod_info {
    int32_t index;
    int32_t status;    /* WML_MOD_*                                    */
    int32_t type_count;
    int32_t func_count;
    int32_t event_count;
    int32_t from_source; /* 1 — собран из исходников wrkmine build      */
    /* Контракт вызова агрегатов: 1 — агрегаты только указателем (WMTA/3,
       бит 0 flags), 0 — агрегаты <=16 байт по полям (WMTA/2 до WRKM-17). */
    int32_t call_abi;
    int32_t meta_format; /* 2 или 3                                     */
    int64_t build_ms;
    char package[160];
    char version[64];
    char mod_name[64];
    char library[192];
    char abi_hash[65];
    char binary_hash[65];
    char reason[256]; /* почему пропущен/не загрузился                */
} wml_mod_info;

#pragma pack(pop)

// ── идентификация ────────────────────────────────────────────────────────
int32_t wml_abi_version(void);
const char *wml_build_id(void); /* 16 hex-символов, стабильно на сборку     */
const char *wml_last_error(void);

// ── кольцо ───────────────────────────────────────────────────────────────
// Создаёт блок (ядро выделяет и выравнивает на 4096). requested_bytes <= 0 —
// умолчание (~2.1 MiB). Адрес возвращается в out_address; фактический размер —
// в out_actual_bytes. Повторный вызов при живом кольце — WML_ERR_EXISTS.
int32_t wml_ring_create(int64_t requested_bytes, int64_t *out_address,
                        int64_t *out_actual_bytes);
int32_t wml_ring_destroy(void);

// Раскладка блока: 14 значений int64, см. docs/native-api.md §«layout».
// words < 14 — WML_ERR_INVALID. Порядок фиксирован, версия — в [11].
int32_t wml_ring_layout(int64_t *out, int32_t words);
// Статистика: 8 значений int64, см. docs §«stats».
int32_t wml_ring_stats(int64_t *out, int32_t words);

// Ставит запись kind в кольцо J2N. payload копируется; len <= maxRecord.
// out_seq — номер записи (коррелирует REPLY). При полном кольце — WML_ERR_BACKPRESSURE.
int32_t wml_publish(int32_t kind, const void *payload, int32_t len,
                    int64_t *out_seq);

// Обрабатывает записи J2N с игрового потока. budget_us <= 0 — без ограничения.
// Возвращает число обработанных записей в out_records. Не вызывать с
// Linker.Option.critical: внутри исполняется код мода.
int32_t wml_pump(int64_t budget_us, int64_t *out_records);

// Дожидается, что в кольце нет «полузаписанных» записей (обе стороны
// согласованы). Вызывать перед закрытием/уничтожением блока.
int32_t wml_barrier(void);

// Постановка команды в JVM из кода мода (или из тестов). desc_id — из таблицы
// дескрипторов (native/src/ring/descriptors.cpp), a/b — два машинных слова.
int32_t wml_submit(int32_t desc_id, int64_t a, int64_t b, int64_t *out_seq);
// Забрать результат команды. WML_ERR_STATE — ответа ещё нет.
int32_t wml_take_result(int64_t seq, int32_t *out_status, int64_t *out_value);

// ── моды ─────────────────────────────────────────────────────────────────
// Сканирует mods_dir, при WML_LOAD_BUILD собирает исходники, проверяет
// .wmMeta/binary_hash, грузит в топологическом порядке (dlopen RTLD_NOW|RTLD_LOCAL)
// и вызывает wm_init. Строки из options_json пока поддерживаются только как
// NULL. Возвращает WML_OK, если загрузился хотя бы один мод; отдельные отказы —
// в wml_mod_info (status/reason).
int32_t wml_load_all(const char *mods_dir, const char *options_json,
                     int32_t flags);
int32_t wml_mod_count(void);
int32_t wml_mod_get(int32_t index, wml_mod_info *out);
// Вызывает wm_unload для загруженных модов в обратном порядке и dlclose.
int32_t wml_unload_all(void);

// Вызов экспорта мода по разобранной сигнатуре.
//  symbol    — "wm$<pkg>$<Type>$<member>" (self добавляется ядром)
//  signature — текст из .wmMeta: "(Small, u32) -> i32"
//  args      — машинные слова; struct <= 16 байт передаётся по полям
//              (по одному слову на поле), крупнее и ссылочные типы — адресом
//  out_value — результат-скаляр (i8..i64/u8..u64/bool/char/указатель/f32/f64
//              приведённый к битам); может быть NULL
//  out_buffer/out_capacity — буфер для агрегатного результата (sret), ядро
//              кладёт его первым аргументом; WITHOUT него агрегатный возврат
//              даёт WML_ERR_INVALID, если out_capacity < size типа — тоже
int32_t wml_call(const char *symbol, const char *signature, const int64_t *args,
                 int32_t argc, int64_t *out_value, void *out_buffer,
                 int64_t out_capacity);

// ── события (контракт 1.0 — регистрация из кода мода) ────────────────────
// fn/ctx — значение-функция WrkMine {fn, ctx}; ядро хранит пару и вызывает
// ((void(*)(void*, void*))fn)(ctx, event_ptr).
int32_t wml_subscribe(int32_t event_id, int32_t prio, void *fn, void *ctx);
int32_t wml_unsubscribe(int32_t event_id, void *fn, void *ctx);
// Диспетчеризация события по реестру (по убыванию prio, затем порядок
// регистрации). out_cancelled — 1, если цепочка прервана.
int32_t wml_dispatch(int32_t event_id, void *event_ptr, int32_t *out_cancelled);

// ── диагностика и завершение ─────────────────────────────────────────────
// Хеш файла: algorithm = "blake3" (стандартный) или "wrkmine" (семантика
// компилятора WrkMine, которой считаются binary_hash/abi_hash в .wmMeta).
// out_hex — 64 hex-символа + NUL, out_size >= 65. Удобно для тестов: сверить
// binary_hash из .wmMeta без разбора формата.
int32_t wml_hash_file(const char* path, const char* algorithm, char* out_hex,
                      int32_t out_size);

// Разбор .wmMeta без загрузки (для тестов и Java-стороны).
int32_t wml_meta_probe(const char *meta_path, wml_meta_info *out);

// Полный останов: unload_all + ring_destroy. Повторный вызов — WML_OK.
void wml_shutdown(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* WMLOADER_WML_API_H */
