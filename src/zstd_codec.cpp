#include "compression_handler/zstd_codec.hpp"

#include <zstd.h>

#include <string>
#include <utility>

namespace compression_handler {
namespace {

[[noreturn]] void throw_zstd(std::size_t code, const char* context) {
  throw CodecError(std::string{context} + ": " + ZSTD_getErrorName(code));
}

void grow_scratch(std::vector<std::byte>& scratch) {
  if (scratch.empty()) {
    scratch.resize(ZSTD_CStreamOutSize());
    return;
  }
  scratch.resize(scratch.size() * 2);
}

}  // namespace

struct ZstdCodec::ZstdContexts {
  ZSTD_CCtx* compress = nullptr;
  ZSTD_DCtx* decompress = nullptr;
};

ZstdCodec::ZstdCodec(ZstdCodec&& other) noexcept
    : MemoryCodec<ZstdCodec>(std::move(other)),
      ctx_(other.ctx_),
      compress_input_bytes_(other.compress_input_bytes_),
      decompress_hint_(other.decompress_hint_) {
  other.ctx_ = nullptr;
  other.compress_input_bytes_ = 0;
  other.decompress_hint_ = 0;
}

ZstdCodec& ZstdCodec::operator=(ZstdCodec&& other) noexcept {
  if (this != &other) {
    MemoryCodec<ZstdCodec>::operator=(std::move(other));
    ctx_ = other.ctx_;
    compress_input_bytes_ = other.compress_input_bytes_;
    decompress_hint_ = other.decompress_hint_;
    other.ctx_ = nullptr;
    other.compress_input_bytes_ = 0;
    other.decompress_hint_ = 0;
  }
  return *this;
}

ZstdCodec::~ZstdCodec() = default;

void ZstdCodec::reset_backend() noexcept {
  if (ctx_ == nullptr) {
    return;
  }
  if (ctx_->compress != nullptr) {
    ZSTD_freeCCtx(ctx_->compress);
    ctx_->compress = nullptr;
  }
  if (ctx_->decompress != nullptr) {
    ZSTD_freeDCtx(ctx_->decompress);
    ctx_->decompress = nullptr;
  }
  delete ctx_;
  ctx_ = nullptr;
  compress_input_bytes_ = 0;
  decompress_hint_ = 0;
}

void ZstdCodec::reserve_compress_output() {
  compress_input_bytes_ = 0;
  output().reserve_capacity(ZSTD_CStreamOutSize());
}

void ZstdCodec::reserve_decompress_output() {
  output().reserve_capacity(ZSTD_DStreamOutSize());
}

void ZstdCodec::start_compress() {
  ctx_ = new ZstdContexts{};
  ctx_->compress = ZSTD_createCCtx();
  if (ctx_->compress == nullptr) {
    delete ctx_;
    ctx_ = nullptr;
    throw CodecError("ZSTD_createCCtx failed");
  }
  const std::size_t reset = ZSTD_CCtx_reset(ctx_->compress, ZSTD_reset_session_only);
  if (ZSTD_isError(reset)) {
    reset_backend();
    throw_zstd(reset, "ZSTD_CCtx_reset");
  }
  scratch().clear();
}

void ZstdCodec::start_decompress() {
  ctx_ = new ZstdContexts{};
  ctx_->decompress = ZSTD_createDCtx();
  if (ctx_->decompress == nullptr) {
    delete ctx_;
    ctx_ = nullptr;
    throw CodecError("ZSTD_createDCtx failed");
  }
  const std::size_t reset = ZSTD_DCtx_reset(ctx_->decompress, ZSTD_reset_session_only);
  if (ZSTD_isError(reset)) {
    reset_backend();
    throw_zstd(reset, "ZSTD_DCtx_reset");
  }
  scratch().clear();
  decompress_hint_ = 0;
}

void ZstdCodec::process_feed(std::span<const std::byte> chunk) {
  if (session() == detail::SessionKind::Compress) {
    ensure_session(detail::SessionKind::Compress, "feed");
    compress_input_bytes_ += chunk.size();
    output().ensure_capacity(ZSTD_compressBound(compress_input_bytes_));

    ZSTD_inBuffer input{
        const_cast<std::byte*>(chunk.data()),
        chunk.size(),
        0,
    };

    while (input.pos < input.size) {
      int finished = 0;
      do {
        if (scratch().empty()) {
          grow_scratch(scratch());
        }

        ZSTD_outBuffer out{
            scratch().data(),
            scratch().size(),
            0,
        };

        const std::size_t remaining =
            ZSTD_compressStream2(ctx_->compress, &out, &input, ZSTD_e_continue);
        if (ZSTD_isError(remaining)) {
          throw_zstd(remaining, "ZSTD_compressStream2");
        }

        if (out.pos > 0) {
          scratch().resize(out.pos);
          append_scratch_to_output();
        } else if (input.pos < input.size) {
          grow_scratch(scratch());
        }

        finished = static_cast<int>(input.pos == input.size);
      } while (!finished);
    }
    return;
  }

  if (session() == detail::SessionKind::Decompress) {
    ensure_session(detail::SessionKind::Decompress, "feed");

    if (output().size() == 0 && !chunk.empty()) {
      const unsigned long long frame_size =
          ZSTD_getFrameContentSize(chunk.data(), chunk.size());
      if (frame_size != ZSTD_CONTENTSIZE_UNKNOWN && frame_size != ZSTD_CONTENTSIZE_ERROR) {
        output().ensure_capacity(static_cast<std::size_t>(frame_size));
      }
    }

    ZSTD_inBuffer input{
        const_cast<std::byte*>(chunk.data()),
        chunk.size(),
        0,
    };

    while (input.pos < input.size) {
      int finished = 0;
      do {
        if (scratch().empty()) {
          scratch().resize(ZSTD_DStreamOutSize());
        }

        ZSTD_outBuffer out{
            scratch().data(),
            scratch().size(),
            0,
        };

        const std::size_t remaining = ZSTD_decompressStream(ctx_->decompress, &out, &input);
        if (ZSTD_isError(remaining)) {
          throw_zstd(remaining, "ZSTD_decompressStream");
        }
        decompress_hint_ = remaining;

        if (out.pos > 0) {
          scratch().resize(out.pos);
          append_scratch_to_output();
        } else if (input.pos < input.size) {
          grow_scratch(scratch());
        }

        finished = static_cast<int>(input.pos == input.size);
      } while (!finished);
    }
  }
}

std::vector<std::byte> ZstdCodec::complete_session() {
  if (session() == detail::SessionKind::Compress) {
    ensure_session(detail::SessionKind::Compress, "finish");

    ZSTD_inBuffer input{nullptr, 0, 0};
    int finished = 0;
    do {
      if (scratch().empty()) {
        grow_scratch(scratch());
      }

      ZSTD_outBuffer out{
          scratch().data(),
          scratch().size(),
          0,
      };

      const std::size_t remaining =
          ZSTD_compressStream2(ctx_->compress, &out, &input, ZSTD_e_end);
      if (ZSTD_isError(remaining)) {
        reset_backend();
        set_session(detail::SessionKind::None);
        throw_zstd(remaining, "ZSTD_compressStream2(end)");
      }

      if (out.pos > 0) {
        scratch().resize(out.pos);
        append_scratch_to_output();
      }

      finished = static_cast<int>(remaining == 0);
    } while (!finished);

    std::vector<std::byte> result = output().take_unconsumed();
    reset_backend();
    set_session(detail::SessionKind::None);
    return result;
  }

  if (session() == detail::SessionKind::Decompress) {
    ensure_session(detail::SessionKind::Decompress, "finish");

    if (decompress_hint_ != 0) {
      ZSTD_inBuffer input{nullptr, 0, 0};
      while (decompress_hint_ != 0) {
        if (scratch().empty()) {
          scratch().resize(ZSTD_DStreamOutSize());
        }

        ZSTD_outBuffer out{
            scratch().data(),
            scratch().size(),
            0,
        };

        decompress_hint_ = ZSTD_decompressStream(ctx_->decompress, &out, &input);
        if (ZSTD_isError(decompress_hint_)) {
          reset_backend();
          set_session(detail::SessionKind::None);
          throw_zstd(decompress_hint_, "ZSTD_decompressStream(finish)");
        }

        if (out.pos > 0) {
          scratch().resize(out.pos);
          append_scratch_to_output();
        } else {
          reset_backend();
          set_session(detail::SessionKind::None);
          throw CodecError("truncated zstd input");
        }
      }
    }

    std::vector<std::byte> result = output().take_unconsumed();
    reset_backend();
    set_session(detail::SessionKind::None);
    return result;
  }

  throw CodecError("finish called without an active session");
}

}  // namespace compression_handler
