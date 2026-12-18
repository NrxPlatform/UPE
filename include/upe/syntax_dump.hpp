#pragma once
#include "upe/cst_builder.hpp"
#include <iosfwd>

namespace upe {
// Stable human-readable diagnostic dump, not a serialization format.
// Leaf bytes are hexadecimal so malformed encodings and NUL are unambiguous.
void dump_tree(std::ostream& out, const RedNode& root);
}
