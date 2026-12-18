#include "upe/grammar.hpp"
#include "check.hpp"
#include <stdexcept>
using namespace upe::grammar;
static std::string fingerprint(RecoveryProfile profile) {
  GrammarBuilder g({"test","1","default","r1"});
  auto root=g.declare_rule("root",{1});
  g.define(root,g.recover(g.literal("x"),std::move(profile)));
  g.set_entrypoint("main",root);
  return std::string(g.freeze()->fingerprint());
}
int main() {
  RecoveryProfile p;
  p.error_node_kind=80; p.sync_bytes=";,;";
  auto q=p; q.sync_bytes=",;";
  CHECK(fingerprint(p)==fingerprint(q));
  q.missing_kind=5;
  CHECK(fingerprint(p)!=fingerprint(q));
  q=p; --q.max_skip_bytes;
  CHECK(fingerprint(p)!=fingerprint(q));
  q=p; q.error_node_kind=81;
  CHECK(fingerprint(p)!=fingerprint(q));

  GrammarBuilder g({"test","1","default","r1"}), other({"other","1","default","r1"});
  auto x=g.literal("x");
  auto rejects=[&](ExprId operand,RecoveryProfile profile) {
    bool rejected=false;
    try { (void)g.recover(operand,std::move(profile)); }
    catch (const std::invalid_argument&) { rejected=true; }
    CHECK(rejected);
  };
  rejects(other.literal("x"),p);
  q=p; q.error_node_kind=0; rejects(x,q);
  q=p; q.sync_tokens={1}; rejects(x,q);
  q=p; q.mode=RecoveryMode::tokens; rejects(x,q);
  q=p; q.mode=RecoveryMode::tokens; q.sync_bytes=""; q.sync_tokens={0}; rejects(x,q);
  q=p; q.max_skip_bytes=0; rejects(x,q);
  // Insertion makes recovery potentially nullable even if its operand consumes.
  q=p; q.missing_kind=5;
  auto root=g.declare_rule("root",{1});
  g.define(root,g.repeat(g.recover(x,q)));
  g.set_entrypoint("main",root);
  CHECK(g.validate().contains("GRAM-05"));
  bool rejected=false;
  try { (void)g.freeze(); } catch (const std::logic_error&) { rejected=true; }
  CHECK(rejected);
  // A potential insertion is a nullable prefix for first-call analysis.
  GrammarBuilder recursive({"test","1","default","r1"});
  auto r=recursive.declare_rule("recursive",{1});
  recursive.define(r,recursive.seq({recursive.recover(recursive.literal("x"),q),recursive.ref(r)}));
  recursive.set_entrypoint("main",r);
  CHECK(recursive.validate().contains("GRAM-04"));
}
