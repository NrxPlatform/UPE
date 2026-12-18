#include "upe/diagnostics.hpp"
#include <stdexcept>
#include <utility>
namespace upe {
static void check(const DiagnosticLocation& loc) {
  if(!loc.source) throw std::invalid_argument("diagnostic requires source");
  (void)loc.source->view(loc.range);
}
void DiagnosticBag::add(Diagnostic d) {
  if(d.code.empty()) throw std::invalid_argument("diagnostic requires stable code");
  check(d.primary);
  for(const auto& related : d.related) check(related.location);
  if (d.recovery) {
    const auto& r = *d.recovery;
    (void)d.primary.source->view(r.skipped);
    if (r.failure_offset > d.primary.source->size() ||
        r.skipped.begin != d.primary.range.begin || r.skipped.end != d.primary.range.end ||
        (r.skipped.begin == r.skipped.end && !r.inserted_kind) || r.expected.empty())
      throw std::invalid_argument("invalid recovery diagnostic provenance");
  }
  entries_.push_back(std::move(d));
}
bool DiagnosticBag::has_errors() const noexcept {
  for(const auto& d:entries_) if(d.severity==Severity::error || d.severity==Severity::fatal) return true;
  return false;
}
}
