# Mission

## Purpose

This project delivers the **`compression_handler`** C++ library: a **simple, clear API** for reading and writing compressed data as if it were a normal file stream—without exposing callers to codec-specific details unless they choose to.

- **Read path (Phase 3):** `CompressionReader` in `compression_reader.hpp` / `compression_reader.cpp`.
- **Write path (Phase 4+):** dedicated write type (e.g. `CompressionWriter`) under the same library and `compression_handler` namespace.
- **Polish (Phase 5):** optional umbrella header (e.g. `compression_handler.hpp`) re-exporting the stable surface.

## What we optimize for

1. **Clarity** — A small public surface (header + shared library) that is easy to adopt and hard to misuse.
2. **Performance** — Efficient I/O and compression paths; avoid unnecessary copies and allocations on hot paths.
3. **Extensibility** — Storage backends (local first, remote later) and codecs (zstd, gzip) plug in behind stable abstractions.
4. **Trust** — Documented behavior, automated tests, and CI that guard regressions.

## Requirements (from project charter)

| Area | Expectation |
|------|-------------|
| Codecs | zstd and gzip (zlib) |
| Distribution | Dynamic library with a minimal public header |
| Storage | Local files first; design so remote sources can be added without API churn |
| Engineering | Git repo, specs/docs, GitHub Actions, tests |
| Build | premake5-generated projects |

## Success criteria

- A developer can open a compressed local file, read/write through a familiar stream-like interface, and close without leaking resources.
- Codec and path are selected explicitly or inferred safely from conventions (e.g. extension / options)—documented, not magic.
- Benchmarks or tests demonstrate competitive throughput vs. using zstd/zlib directly for equivalent buffer sizes.
- CI is green on supported platforms; public API changes are reflected in docs and semver policy (once versioning is adopted).

## Non-goals (for now)

- Supporting every compression format (bzip2, lz4-only, etc.) in v1.
- Full-featured remote filesystem clients (S3 SDK, etc.) in the first release—only hooks and design that make them straightforward later.
- Language bindings beyond C/C++ (may follow once the C API is stable).

## Principles

- **Prefer composition** — Backends and codecs are swappable; `CompressionReader` (and future write types) stay thin facades over them.
- **Fail loudly** — Invalid paths, unknown codecs, and I/O errors return clear status; no silent corruption.
- **Measure before tuning** — Optimize after tests and profiling, not by assumption.
