#include "upe/grammar.hpp"
#include "check.hpp"
#include <stdexcept>
#include <type_traits>
#include <utility>
using namespace upe::grammar;

static_assert(!std::is_copy_constructible_v<GrammarBuilder>);
static_assert(!std::is_copy_assignable_v<GrammarBuilder>);
static void reject(auto f) {
  try { f(); } catch (const std::invalid_argument&) { return; }
  CHECK(false);
}
int main() {
  LanguageKey key{"synthetic","1","default","r1"};
  GrammarBuilder a(key), b(key);
  auto foreign = a.token(11);
  auto local = b.token(22);
  CHECK(foreign.value == local.value);
  auto root = b.declare_rule("root",{1});
  reject([&]{ b.define(root,foreign); });
  reject([&]{ b.define(root,{}); });
  reject([&]{ b.choice({local,foreign}); });
  reject([&]{ b.seq({foreign,local}); });
  reject([&]{ b.node(2,foreign); });
  reject([&]{ b.optional(foreign); });
  reject([&]{ b.repeat(foreign); });
  reject([&]{ b.one_or_more(foreign); });
  reject([&]{ b.and_predicate(foreign); });
  reject([&]{ b.not_predicate(foreign); });
  reject([&]{ b.set_token_namespace({0,1}); });
  b.set_token_namespace({4,1});
  reject([&]{ b.set_token_namespace({4,2}); });
  GrammarBuilder moved(std::move(b));
  reject([&]{ b.ref(root); });
  reject([&]{ b.repeat(local); });
  a = std::move(moved);
  reject([&]{ a.define(root,foreign); });
  a.define(root,local);
  a.set_entrypoint("main",root);
  auto frozen = a.freeze();
  CHECK(frozen->expressions().size() == 1);
  CHECK(frozen->expressions().front().kind_id == 22);
  CHECK(frozen->token_namespace().language == 4);
  auto fingerprint = [&](unsigned revision) {
    GrammarBuilder other(key);
    other.set_token_namespace({4,revision});
    auto r = other.declare_rule("root",{1});
    other.define(r,other.token(22));
    other.set_entrypoint("main",r);
    return std::string(other.freeze()->fingerprint());
  };
  CHECK(frozen->fingerprint() == fingerprint(1));
  CHECK(frozen->fingerprint() != fingerprint(2));
}
