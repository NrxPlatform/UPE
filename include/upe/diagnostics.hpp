#pragma once
#include "upe/source.hpp"
#include <vector>
#include <optional>

namespace upe {
enum class Severity { note, warning, error, fatal };
struct DiagnosticLocation { std::shared_ptr<const SourceSnapshot> source; ByteRange range; };
struct RelatedLocation { DiagnosticLocation location; std::string message; };
struct RecoveryInfo {
  ByteOffset failure_offset{};
  ByteRange skipped{}; // insertion point, if any, is skipped.end
  std::uint32_t inserted_kind{}; // zero = none; namespace from parse result
  std::vector<std::string> expected;
  bool committed_failure{};
};
struct Diagnostic { 
  std::string code; Severity severity{}; 
  DiagnosticLocation primary; 
  std::string message; std::vector<RelatedLocation> related;
  std::optional<RecoveryInfo> recovery{}; 
};
class DiagnosticBag final {
public:
  void add(Diagnostic diagnostic);
  const std::vector<Diagnostic>& entries() const noexcept { return entries_; }
  bool has_errors() const noexcept;
private:
  std::vector<Diagnostic> entries_;
};
}
