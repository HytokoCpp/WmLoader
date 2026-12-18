# BLAKE3 (upstream C)

Официальная эталонная реализация BLAKE3, версия 1.5.5,
https://github.com/BLAKE3-team/BLAKE3 (файлы `c/blake3.c`, `c/blake3.h`,
`c/blake3_impl.h`, `c/blake3_dispatch.c`, `c/blake3_portable.c`).

Лицензия: CC0-1.0 / Apache-2.0 (см. `LICENSE_CC0`). Код не изменялся.

Собирается в переносимом режиме: CMakeLists ядра определяет
`BLAKE3_NO_SSE2 BLAKE3_NO_SSE41 BLAKE3_NO_AVX2 BLAKE3_NO_AVX512 BLAKE3_NO_NEON`,
поэтому SIMD-файлы (`blake3_sse2.c`, `blake3_avx2.c`, `blake3_neon.c`, …) не нужны.
Если позже понадобится скорость — добавить нужные файлы и снять соответствующий
`BLAKE3_NO_*`.

Совместимость проверяется тестом `wml_smoke --blake3`: дайджест на векторе «abc»
и на реальных `.dylib` из `WrkMine/build` обязан совпадать с `binary_hash`
из `.wmMeta`.
