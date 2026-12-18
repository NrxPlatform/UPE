#include "native_fixture.hpp"
using namespace fixture;
static NativeResult first(NativeParseContext&) { return mismatch(); }
static NativeResult second(NativeParseContext&) { return mismatch("other"); }
static std::shared_ptr<const FrozenGrammar> binding(NativeCallback cb,NativeInputMode mode,
                                                    std::shared_ptr<const void> owner={}) {
  Grammar f;
  f.g.register_native(descriptor(1,"hook",mode),cb,std::move(owner));
  return f.freeze(f.g.native({1}));
}
int main() {
  auto one=binding(first,NativeInputMode::bytes);
  auto two=binding(second,NativeInputMode::bytes);
  CHECK(one->fingerprint()==two->fingerprint()); // address-independent, revision is author responsibility
  CHECK(one->fingerprint()!=binding(first,NativeInputMode::tokens)->fingerprint());
  CHECK(one->native_rules().front().callback==first);
  auto pin=std::make_shared<int>(42);
  std::weak_ptr<int> weak=pin;
  auto pinned=binding(first,NativeInputMode::bytes,pin);
  pin.reset();
  CHECK(!weak.expired());
  auto result=parse_full(whole(""),pinned,Scannerless{1},options());
  failed(result,Status::no_match,FailureReason::unexpected_input);
  pinned.reset(); CHECK(!weak.expired()); // result owns the frozen grammar
  result.grammar.reset(); CHECK(weak.expired());
  Grammar f;
  bool rejected=false;
  try { f.g.register_native(descriptor(),nullptr); } catch (const std::invalid_argument&) { rejected=true; }
  CHECK(rejected);
  auto unsafe=descriptor(); unsafe.supports_rollback=false;
  f.g.register_native(unsafe,first);
  f.g.define(f.root,f.g.native({1})); f.g.set_entrypoint("main",f.root);
  CHECK(f.g.validate().contains("GRAM-11"));
}
