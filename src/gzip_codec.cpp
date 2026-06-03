#include "compression_handler/gzip_codec.hpp"

#include <zlib.h>

#include <string>
#include <utility>

namespace compression_handler {
namespace {

constexpr int kGzipWindowBits = 15 + 16;
constexpr std::size_t kDefaultGzipOutputCapacity = 16 * 1024;

[[noreturn]] void throw_zlib(int code, const char* context) {
  throw CodecError(std::string{context} + ": zlib error " + std::to_string(code));
}

void grow_scratch(std::vector<std::byte>& scratch) {
  if (scratch.empty()) {
    scratch.resize(kDefaultGzipOutputCapacity);
    return;
  }
  scratch.resize(scratch.size() * 2);
}

}  // namespace

struct GzipCodec::ZlibStream {
  z_stream stream{};
  detail::SessionKind kind = detail::SessionKind::None;
  bool initialized = false;
};

GzipCodec::GzipCodec(GzipCodec&& other) noexcept
    : MemoryCodec<GzipCodec>(std::move(other)),
      stream_(other.stream_),
      compress_input_bytes_(other.compress_input_bytes_),
      decompress_at_end_(other.decompress_at_end_) {
  other.stream_ = nullptr;
  other.compress_input_bytes_ = 0;
  other.decompress_at_end_ = false;
}

GzipCodec& GzipCodec::operator=(GzipCodec&& other) noexcept {
  if (this != &other) {
    MemoryCodec<GzipCodec>::operator=(std::move(other));
    stream_ = other.stream_;
    compress_input_bytes_ = other.compress_input_bytes_;
    decompress_at_end_ = other.decompress_at_end_;
    other.stream_ = nullptr;
    other.compress_input_bytes_ = 0;
    other.decompress_at_end_ = false;
  }
  return *this;
}

GzipCodec::~GzipCodec() = default;

void GzipCodec::reset_backend() noexcept {
  if (stream_ != nullptr && stream_->initialized) {
    if (stream_->kind == detail::SessionKind::Compress) {
      deflateEnd(&stream_->stream);
    } else if (stream_->kind == detail::SessionKind::Decompress) {
      inflateEnd(&stream_->stream);
    }
    stream_->initialized = false;
    stream_->kind = detail::SessionKind::None;
  }
  delete stream_;
  stream_ = nullptr;
  compress_input_bytes_ = 0;
  decompress_at_end_ = false;
}

void GzipCodec::reserve_compress_output() {
  compress_input_bytes_ = 0;
  output().reserve_capacity(kDefaultGzipOutputCapacity);
}

void GzipCodec::reserve_decompress_output() {
  output().reserve_capacity(kDefaultGzipOutputCapacity);
}

void GzipCodec::start_compress() {
  stream_ = new ZlibStream{};
  stream_->stream = z_stream{};
  const int code = deflateInit2(&stream_->stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED,
                                kGzipWindowBits, 8, Z_DEFAULT_STRATEGY);
  if (code != Z_OK) {
    delete stream_;
    stream_ = nullptr;
    throw_zlib(code, "deflateInit2");
  }
  stream_->initialized = true;
  stream_->kind = detail::SessionKind::Compress;
  scratch().clear();
}

void GzipCodec::start_decompress() {
  stream_ = new ZlibStream{};
  stream_->stream = z_stream{};
  const int code = inflateInit2(&stream_->stream, kGzipWindowBits);
  if (code != Z_OK) {
    delete stream_;
    stream_ = nullptr;
    throw_zlib(code, "inflateInit2");
  }
  stream_->initialized = true;
  stream_->kind = detail::SessionKind::Decompress;
  scratch().clear();
  decompress_at_end_ = false;
}

void GzipCodec::process_feed(std::span<const std::byte> chunk) {
  if (session() == detail::SessionKind::Compress) {
    ensure_session(detail::SessionKind::Compress, "feed");
    compress_input_bytes_ += chunk.size();
    const uLong bound = deflateBound(&stream_->stream, static_cast<uLong>(compress_input_bytes_));
    output().ensure_capacity(static_cast<std::size_t>(bound));
  } else {
    ensure_session(detail::SessionKind::Decompress, "feed");
  }

  z_stream& strm = stream_->stream;
  strm.next_in = reinterpret_cast<Bytef*>(const_cast<std::byte*>(chunk.data()));
  strm.avail_in = static_cast<uInt>(chunk.size());

  const int flush = Z_NO_FLUSH;
  while (strm.avail_in > 0) {
    do {
      if (scratch().empty()) {
        grow_scratch(scratch());
      }

      strm.next_out = reinterpret_cast<Bytef*>(scratch().data());
      strm.avail_out = static_cast<uInt>(scratch().size());

      const int code =
          (session() == detail::SessionKind::Compress) ? deflate(&strm, flush) : inflate(&strm, flush);
      if (session() == detail::SessionKind::Decompress && code == Z_STREAM_END) {
        decompress_at_end_ = true;
      } else if (code != Z_OK && code != Z_BUF_ERROR) {
        throw_zlib(code, session() == detail::SessionKind::Compress ? "deflate" : "inflate");
      }

      const std::size_t produced = scratch().size() - strm.avail_out;
      if (produced > 0) {
        scratch().resize(produced);
        append_scratch_to_output();
        scratch().clear();
      }
    } while (strm.avail_out == 0 && strm.avail_in > 0);
  }
}

std::vector<std::byte> GzipCodec::complete_session() {
  if (session() == detail::SessionKind::Compress) {
    ensure_session(detail::SessionKind::Compress, "finish");
    z_stream& strm = stream_->stream;

    int code = Z_OK;
    do {
      if (scratch().empty()) {
        grow_scratch(scratch());
      }
      strm.next_in = nullptr;
      strm.avail_in = 0;
      strm.next_out = reinterpret_cast<Bytef*>(scratch().data());
      strm.avail_out = static_cast<uInt>(scratch().size());
      code = deflate(&strm, Z_FINISH);
      if (code != Z_OK && code != Z_BUF_ERROR && code != Z_STREAM_END) {
        reset_backend();
        set_session(detail::SessionKind::None);
        throw_zlib(code, "deflate(finish)");
      }
      const std::size_t produced = scratch().size() - strm.avail_out;
      if (produced > 0) {
        scratch().resize(produced);
        append_scratch_to_output();
        scratch().clear();
      }
    } while (code != Z_STREAM_END);

    std::vector<std::byte> result = output().take_unconsumed();
    reset_backend();
    set_session(detail::SessionKind::None);
    return result;
  }

  if (session() == detail::SessionKind::Decompress) {
    ensure_session(detail::SessionKind::Decompress, "finish");
    z_stream& strm = stream_->stream;

    if (!decompress_at_end_) {
      strm.next_in = nullptr;
      strm.avail_in = 0;

      for (;;) {
        if (scratch().empty()) {
          grow_scratch(scratch());
        }
        strm.next_out = reinterpret_cast<Bytef*>(scratch().data());
        strm.avail_out = static_cast<uInt>(scratch().size());

        const int code = inflate(&strm, Z_FINISH);
        const std::size_t produced = scratch().size() - strm.avail_out;

        if (code == Z_STREAM_END) {
          if (produced > 0) {
            scratch().resize(produced);
            append_scratch_to_output();
          }
          decompress_at_end_ = true;
          break;
        }

        if (code == Z_DATA_ERROR || code == Z_STREAM_ERROR || code == Z_NEED_DICT) {
          reset_backend();
          set_session(detail::SessionKind::None);
          throw_zlib(code, "inflate(finish)");
        }

        // Z_FINISH with no input left but stream incomplete (truncated gzip).
        if (strm.avail_in == 0 &&
            (code == Z_BUF_ERROR || (code == Z_OK && produced == 0))) {
          reset_backend();
          set_session(detail::SessionKind::None);
          throw CodecError("truncated gzip input");
        }

        if (code != Z_OK && code != Z_BUF_ERROR) {
          reset_backend();
          set_session(detail::SessionKind::None);
          throw_zlib(code, "inflate(finish)");
        }

        if (produced > 0) {
          scratch().resize(produced);
          append_scratch_to_output();
          scratch().clear();
          continue;
        }

        reset_backend();
        set_session(detail::SessionKind::None);
        throw CodecError("truncated gzip input");
      }
    }

    if (!decompress_at_end_) {
      reset_backend();
      set_session(detail::SessionKind::None);
      throw CodecError("truncated gzip input");
    }

    std::vector<std::byte> result = output().take_unconsumed();
    reset_backend();
    set_session(detail::SessionKind::None);
    return result;
  }

  throw CodecError("finish called without an active session");
}

}  // namespace compression_handler
