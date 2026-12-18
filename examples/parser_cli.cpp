// Synthetic frontend for demonstrating the Phase 2 runtime, not a language frontend.
#include "upe/peg.hpp"
#include "upe/syntax_dump.hpp"
#include <fstream>
#include <iostream>
#include <cstdio>
#include <string_view>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
using namespace upe;
using namespace upe::parse;
using namespace upe::grammar;
const LanguageKey key{"synthetic-assignment","1","demo","r1"};
std::shared_ptr<const FrozenGrammar> demo_grammar() {
  GrammarBuilder g(key);
  g.set_token_namespace({1,1});
  auto root = g.declare_rule("document",{1});
  RecoveryProfile value;
  value.error_node_kind = 20;
  value.sync_bytes = ";\r\n";
  value.missing_kind = 2;
  auto end = value;
  end.error_node_kind = 21;
  end.sync_bytes = "a\r\n";
  end.missing_kind = 3;
  auto assignment = g.node(10,g.seq({g.literal("a="),g.cut(),
    g.recover(g.literal("b"),value),g.recover(g.literal(";"),end)}));
  g.define(root,g.repeat(g.choice({assignment,g.literal("\r\n"),g.literal("\n")})));
  g.set_entrypoint("main",root);
  return g.freeze();
}
const char* status_name(Status status) {
  switch (status) {
    case Status::success: return "success";
    case Status::recovered: return "recovered";
    case Status::no_match: return "no_match";
    case Status::committed_failure: return "committed_failure";
    case Status::limit_exceeded: return "limit_exceeded";
    case Status::cancelled: return "cancelled";
    case Status::internal_error: return "internal_error";
    case Status::unsupported_configuration: return "unsupported_configuration";
  }
  return "unknown";
}
}
int main(int argc, char** argv) {
  if (argc < 3 || argc > 4 || (argc == 4 && std::string_view(argv[3]) != "--strict") ||
      (std::string_view(argv[1]) != "dump" && std::string_view(argv[1]) != "reconstruct")) {
    std::cerr << "usage: parser_cli dump|reconstruct FILE [--strict]\n"
                 "synthetic grammar: zero or more a=b; assignments and CRLF/LF separators\n";
    return 2;
  }
  try {
    std::ifstream in(argv[2],std::ios::binary);
    if (!in) throw std::runtime_error("cannot open input");
    ParseOptions options{key,"main",100,{},argc != 4};
    std::string bytes;
    char buffer[4096];
    while (in) {
      in.read(buffer,sizeof buffer);
      const auto count=static_cast<std::size_t>(in.gcount());
      if (count > options.limits.max_input_bytes-bytes.size()) {
        std::cerr << "limit_exceeded: input byte limit\n";
        return 2;
      }
      bytes.append(buffer,count);
    }
    if (in.bad() || !in.eof()) throw std::runtime_error("input read failure");
    auto source = SourceSnapshot::create(std::move(bytes),argv[2]);
    auto result = parse_full(SourceSlice(source,{0,source->size()}),demo_grammar(),Scannerless{1},options);
    std::cerr << status_name(result.outcome.status) << '\n';
    for (const auto& d : result.diagnostics)
      std::cerr << d.code << " [" << d.primary.range.begin << ',' << d.primary.range.end
                << "): " << d.message << '\n';
    if (result.tree) {
      if (std::string_view(argv[1]) == "dump") dump_tree(std::cout,RedNode(result.tree));
      else {
#ifdef _WIN32
        if (_setmode(_fileno(stdout),_O_BINARY) == -1)
          throw std::runtime_error("cannot set binary output");
#endif
        std::cout << result.tree->reconstruct();
      }
      if (!std::cout) throw std::runtime_error("output failure");
    } else if (result.outcome.failure)
      std::cerr << result.outcome.failure->offset << ": "
                << (result.outcome.failure->reason==FailureReason::allocation_failure ?
                    "allocation or container capacity failure" : result.outcome.failure->message.c_str()) << '\n';
    if (result.outcome.status == Status::success) return 0;
    if (result.outcome.status == Status::recovered || result.outcome.status == Status::no_match ||
        result.outcome.status == Status::committed_failure) return 1;
    return 2;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
  }
}
