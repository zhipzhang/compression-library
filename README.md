## compression_handler

C++ library (`compression_handler` namespace) for efficient zstd/gzip I/O. **Read path:** `CompressionReader` (`compression_reader.hpp`). **Write path:** planned in Phase 4 (`compression_writer`).

Built with `premake5`; see `specs/mission.md` and `specs/roadmap.md`.

Some requirements:
- Git repo with documents, github workflow, tests
- the file should support local, remote (easily to extend)
- support zstd, gzip compression
- Highly efficient
- A dynamic library, simple header file.

## Build

**Dependencies:** `libzstd` and `zlib` (e.g. `brew install zstd zlib` on macOS).

Optional overrides for non-default installs:

- `ZSTD_ROOT` — root containing `include/` and `lib/`
- `ZLIB_ROOT` — root containing `include/` and `lib/`

```bash
premake5 gmake
make -C build config=debug_macosx64
./bin/Debug/tests
```
