# Tech stack

## Language and packaging

| Choice | Role |
|--------|------|
| **C++17** (or project-agreed standard) | Implementation language |
| **Shared library** | Primary deliverable for linking into apps |
| **Single (or few) public headers** | Stable C++ API under **`compression_handler`**; **`CompressionReader`** (read), write type TBD; consider `extern "C"` shim later if needed |

## Build system

| Tool | Role |
|------|------|
| **premake5** | Generate IDE / Makefile / Ninja projects per OS |
| **Native toolchain** | clang++/g++ on Unix; MSVC on Windows (targets TBD in CI matrix) |

Generated artifacts should live under a conventional output dir (e.g. `bin/`, `lib/`) and stay out of version control.

## Compression

| Codec | Library | Notes |
|-------|---------|--------|
| **zstd** | libzstd | Primary for speed/ratio tradeoffs |
| **gzip** | zlib (or system zlib) | DEFLATE with gzip wrapper |

Codec selection is explicit in API or options—not runtime autodetect unless specified and tested.

## I/O and storage abstraction

| Layer | v1 | Later |
|-------|----|--------|
| **Local files** | `std::filesystem` + platform file APIs | — |
| **Remote** | Interface only / stub | HTTP range reads, object stores, etc. |

Backends implement a narrow contract: open, read, write, seek (if supported), size/hints, close—so codecs stay backend-agnostic.

## Quality and delivery

| Tool | Role |
|------|------|
| **Git** | Source control |
| **GitHub Actions** | Build, test, optional lint on push/PR |
| **Unit / integration tests** | **doctest** (vendored header in `tests/vendor/`) |
| **Docs** | `README.md` + `specs/` constitution; API comments in public headers |

Optional later: sanitizers (ASan/UBSan), `clang-tidy`, coverage upload.

## Repository layout (target)

```
compression_handler/
  premake5.lua
  include/          # public headers
  src/              # library implementation
  tests/
  specs/            # mission, stack, roadmap
  .github/workflows/
```

## Dependencies policy

- Prefer **system or package-manager** zstd/zlib where CI allows; vendor only if reproducibility requires it.
- Document minimum library versions in README when known.
- No hidden transitive dependencies in the public header unless unavoidable (PIMPL/idoms encouraged).

## Platforms (initial target)

Define explicitly in CI; suggested starting set:

- Linux (x86_64)
- macOS (Apple Silicon or universal, as available)

Windows can follow once premake + zlib/zstd linking is verified.
