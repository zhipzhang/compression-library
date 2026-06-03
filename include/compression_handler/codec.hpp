#pragma once

namespace compression_handler {

/// Codec selection. @c Auto infers @c .zst / @c .gz from path only; otherwise pass @c Zstd or @c Gzip.
enum class Codec { Auto, Zstd, Gzip };

}  // namespace compression_handler
