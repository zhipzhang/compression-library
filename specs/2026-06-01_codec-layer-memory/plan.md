# Phase 2 implementation plan

Numbered task groups in dependency order. Complete each group before relying on it in the next.

---

## 1. API design and experimental headers

1. Add headers for **`ZstdCodec`** and **`GzipCodec`** with experimental stability banner and `compression_reader` namespace.
2. Define **compress session:** `begin_compress()` → `feed` → optional `consume(size)` → `finish()` → `std::vector<std::byte>` (copy of remainder).
3. Define **decompress session:** same with decompress semantics.
4. Define **`consume(std::size_t size)`** on `MemoryCodec`: span over `[read, min(read+size, write))`, advance **read**; document span invalidation on next `feed` / `consume` / `finish`.
5. Add **one-shot** `compress(span)` / `decompress(span)` as wrappers over sessions.
6. Document invalid-state rules (e.g. no `feed` / `consume` after `finish` without new `begin_*`) and exception behavior; distinguish **`feed`** / **`consume`** from **`Backend::read`** / **`Backend::write`** in comments.
7. Keep codec headers independent of **`backend.hpp`**.

---

## 2. Build and dependency wiring

1. Extend **`premake5.lua`**: link `zstd` and `z` for library + tests.
2. Read **`ZSTD_ROOT`** / **`ZLIB_ROOT`** (or agreed names) in premake; add `includedirs` / `libdirs` when set.
3. Verify debug build on macOS with system/Homebrew libs.
4. Update **`compile_flags.txt`** if needed for clangd.
5. README blurb: install deps + optional env vars.

---

## 2b. Session output buffer (`r_remaining` / `w_remaining`)

1. Track **`r_remaining`** (unconsumed count), **`w_remaining`** (writable slack), and **read offset** on one backing `std::vector<std::byte>`.
2. **`compact_to_front()`** before **`ensure_capacity`** / **`append`** when slack is low — reuses prefix freed by **`consume`**.
3. **`consume(size)`** — span at read offset, advance read offset; **`take_unconsumed()`** — copy + reset for **`finish()`**.
4. Wire **`MemoryCodec::consume(size)`** on public codecs.

---

## 3. zstd implementation

1. **Compress session:** `ZSTD_CCtx` (or stream API) with repeated `feed`; intermediate output visible via `consume()`; `finish` ends frame and returns remaining buffer.
2. **Decompress session:** `ZSTD_DCtx` + stream decompress; `consume` for ready plaintext; `finish` when frame complete.
3. **One-shot** methods delegate to sessions.
4. Map all zstd errors to **exceptions** with context.
5. RAII for contexts; no leak on exception mid-session.

---

## 4. gzip (zlib) implementation

1. **Compress session:** `deflateInit2` (gzip wrapper), `deflate` on each `feed`, `finish` with `Z_FINISH`.
2. **Decompress session:** `inflateInit2`, `inflate` per chunk, `finish` when stream ended.
3. **One-shot** wrappers; same invalid-state rules as zstd.
4. Map zlib errors to **exceptions**.

---

## 5. Tests (doctest)

1. **zstd one-shot round-trip:** payload ≥1 KiB, `compress` → `decompress`, byte-equal.
2. **gzip one-shot round-trip:** same, independent payload.
3. **zstd chunked compress:** split plaintext into ≥2 `feed` calls, `finish`, decompress (one-shot or chunked `feed`), compare.
4. **gzip chunked compress:** same for gzip.
5. **Empty input:** session with zero `feed` calls then `finish` (or one-shot empty); document expected output.
6. **Corrupt decompress:** garbage bytes → **exception** (per codec).
7. **Invalid state:** e.g. `feed` after `finish` without new session → **exception** (one test).
8. **Incremental consume (per codec):** multi-`feed` session with `consume(size)` between feeds; copied spans + `finish()` vector equals one-shot result (compress and decompress).

---

## 6. Documentation and roadmap hygiene

1. PR references `specs/2026-06-01_codec-layer-memory/`.
2. Update [roadmap.md](../roadmap.md) Phase 2 when [validation.md](./validation.md) passes.
3. Note deviations in PR or requirements appendix.
