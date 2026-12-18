#pragma once
#include "upe/lexical.hpp"
#include <cstdint>
#include <optional>
#include <string>

namespace upe::parse {
enum class NativeInputMode { any, bytes, tokens };
enum class NativeMatch { match, no_match };
struct NativeResult {
  NativeMatch status{NativeMatch::no_match};
  std::string expected{}; // optional description on mismatch
};
struct NativeToken {
  TokenIdentity kind;
  ElementClass type;
  ByteRange range;
};

// Borrowed for one callback only. No source/session/builder pointers escape.
// All operations charge work and poll cancellation; fatal operation errors
// are sticky even if a callback catches the implementation exception.
// Trusted C++ callbacks must never retain the context, use external effects,
// or spin without calling step(). No arbitrary-code sandbox is implied.
class NativeParseContext {
public:
  NativeParseContext(const NativeParseContext&) = delete;
  NativeParseContext& operator=(const NativeParseContext&) = delete;
  virtual void step() = 0;
  virtual NativeInputMode input_mode() = 0;
  virtual ByteOffset position() = 0; // absolute
  virtual ByteOffset remaining() = 0;
  virtual std::optional<unsigned char> peek_byte(ByteOffset relative = 0) = 0;
  virtual void consume_bytes(ByteOffset count, TokenKind kind) = 0;
  // Physical token operations: trivia is explicit; lexical errors cannot be
  // consumed as clean syntax. Repair belongs to an explicit recovery boundary.
  virtual std::optional<NativeToken> peek_token() = 0;
  virtual std::optional<std::string> peek_token_text() = 0; // owned spelling, work charged per byte
  virtual bool consume_token(TokenKind expected) = 0;
  virtual void start_node(std::uint32_t kind) = 0;
  virtual void finish_node() = 0;
  // Context reads require checkpointed policy; writes additionally require
  // transactional effects. Context values are append-only in this version.
  virtual std::optional<std::uint64_t> context_at(std::size_t index) = 0;
  virtual void push_context(std::uint64_t value) = 0;
  virtual std::optional<std::uint32_t> mode() = 0;
  virtual std::optional<std::uint32_t> indent() = 0;
  virtual void push_mode(std::uint32_t value) = 0;
  virtual void pop_mode() = 0;
  virtual void push_indent(std::uint32_t value) = 0;
  virtual void pop_indent() = 0;
protected:
  NativeParseContext() = default;
  virtual ~NativeParseContext() = default;
};
using NativeCallback = NativeResult (*)(NativeParseContext&);
} // namespace upe::parse
