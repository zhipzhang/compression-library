## Compression Reader for zstd/zlib

It's a cpp projects based on `premake5`, the main aim of this project is to provide a simple and clear interface to read/write compressed files via **`CompressionHandler`** (one type for both directions).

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
