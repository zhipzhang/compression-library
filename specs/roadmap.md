# Roadmap

High-level implementation order in **small phases**. Each phase should end with something buildable or testable before moving on.

---

## Phase 0 — Skeleton ✅

- Add `premake5.lua` (static + shared lib targets, test project).
- Create `include/` + `src/` with a placeholder export (e.g. version string).
- Pick test framework; one smoke test that links the library.
- `.gitignore` for build artifacts.
- **Done when:** `premake5` → build → test passes locally.

**Status:** Done — doctest smoke test; build with `premake5 gmake && make -C build config=debug_macosx64`, run `bin/Debug/tests`.

---

## Phase 1 — Local uncompressed I/O ✅

- Define backend interface (open, read, write, close, error type).
- Implement **local file** backend only.
- **Done when:** tests read/write a round-trip file with no compression.

**Status:** Done — experimental `compression_handler/backend.hpp`, `LocalFileBackend`, doctest in `tests/backend_test.cpp`. Spec: `specs/2026-06-01_local-uncompressed-io/`.

---

## Phase 2 — Codec layer (memory) ✅

- Wrap **zstd** compress/decompress on in-memory buffers.
- Wrap **gzip** (zlib) compress/decompress on buffers.
- Session API: `feed` chunks, optional **`consume(size)`** (span into session buffer; read cursor advances), then **`finish()`** (copy of all remaining unconsumed bytes as `std::vector<std::byte>`).
- **Done when:** buffer round-trip tests for both codecs pass, including incremental **`consume()`** coverage per spec.

**Status:** Done — `ZstdCodec` / `GzipCodec`, `MemoryCodec` + `SessionOutputBuffer` (2× growth, env max cap). Spec: `specs/2026-06-01_codec-layer-memory/`.

---

## Phase 3 — `CompressionReader` read path ✅

- Introduce `CompressionReader` in `compression_reader.cpp` / `compression_reader.hpp`, composing backend + decompressor (read mode).
- Open local `.zst` / `.gz` (or explicit codec option); sequential read API.
- **Done when:** read golden compressed fixtures and match known plaintext.

**Status:** Done — `CompressionReader` read API (`read(span)`, `read(char*, len)`, `read_all()`), `StorageBackend` injection with default `LocalFileBackend`, in-test fixtures, `benchmarks/read_throughput.cpp`. Spec: `specs/2026-06-02_compression-handler-read-path/`.

---

## Phase 3.5 — Library naming (`compression_handler`) ✅

- Rename library, namespace, and include tree from `compression_reader` → `compression_handler`.
- Rename read type and sources from `CompressionHandler` / `compression_handler.cpp` → `CompressionReader` / `compression_reader.cpp`.
- Update premake targets, tests, benchmarks, and docs to match.
- **Done when:** build and tests pass with the new names.

**Status:** Done — namespace `compression_handler`, public header `include/compression_handler/compression_reader.hpp`, premake projects `compression_handler` / `compression_handler_static`.

---

## Phase 4 — Write path ✅

- Add write-side API (e.g. `CompressionWriter` in `compression_writer.cpp`) under the same `compression_handler` library.
- Compress on write; buffer compressed output and flush to backend when full; drain remainder on `close`.
- **Done when:** writer → `CompressionReader` round-trip tests pass for zstd and gzip (CLI decompress optional spot-check).

**Status:** Done — `CompressionWriter` (`compression_writer.hpp` / `compression_writer.cpp`), shared `codec.hpp`, `tests/compression_writer_test.cpp`. Spec: `specs/2026-06-03_compression-writer-write-path/`.

---

## Phase 5 — Public API polish

- Single primary header (e.g. `compression_handler.hpp`); hide internals (PIMPL or private headers).
- Document ownership, threading, and error semantics.
- **Done when:** README example compiles against installed/shared lib layout.

---

## Phase 6 — CI and docs

- GitHub workflow: configure, build, run tests (Linux + macOS if feasible).
- Badge in README; link to `specs/mission.md`.
- **Done when:** green CI on default branch for supported matrix.

---

## Phase 7 — Performance pass

- Identify copy hot paths; buffer sizing defaults.
- Optional micro-benchmark or regression threshold in CI (loose).
- **Done when:** documented baseline or benchmark target in specs/README.

---

## Phase 8 — Remote-ready (design, not full product)

- Extend backend interface for range/async-friendly reads (signatures + doc).
- Stub or minimal HTTP/local-test double backend.
- **Done when:** read/write facades can be constructed with a non-file backend in tests without changing codec code.

---

## Out of scope until post-v1

- Full S3/cloud backends
- Seekable random access in compressed streams (unless explicitly specced later)
- Windows CI (track as follow-up issue)
