#include "upe/syntax_dump.hpp"
#include <ostream>
#include <utility>

namespace upe {
void dump_tree(std::ostream& out, const RedNode& root) {
  struct Item { RedNode node; std::size_t depth; };
  std::vector<Item> pending{{root,0}};
  constexpr char hex[] = "0123456789abcdef";
  while (!pending.empty()) {
    auto item = std::move(pending.back()); pending.pop_back();
    const auto& node = item.node;
    const auto range = node.range();
    for (std::size_t i=0; i<item.depth; ++i) out << "  ";
    if (node.is_leaf()) {
      const auto leaf = node.leaf();
      switch (leaf.type()) {
        case ElementClass::token: out << "token"; break;
        case ElementClass::trivia: out << "trivia"; break;
        case ElementClass::error: out << "error-leaf"; break;
        case ElementClass::missing: out << "missing"; break;
      }
      const auto id = leaf.kind();
      out << " kind=" << id.language << ':' << id.revision << ':' << id.kind;
    } else {
      out << (node.is_error() ? "error-node" : "node") << " kind=" << node.kind();
    }
    out << " [" << range.begin << ',' << range.end << ')';
    if (node.is_leaf()) {
      out << " hex=";
      for (unsigned char byte : node.bytes()) out << hex[byte >> 4] << hex[byte & 15];
    }
    out << '\n';
    auto children = node.children();
    for (auto it=children.rbegin(); it!=children.rend(); ++it)
      pending.push_back({std::move(*it),item.depth+1});
  }
}
}
