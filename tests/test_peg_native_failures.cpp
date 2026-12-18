#include "native_fixture.hpp"
using namespace fixture;
static NativeResult overread(NativeParseContext& c) { (void)c.peek_byte(1); return match(); }
static NativeResult beyond(NativeParseContext& c) { c.consume_bytes(3,1); return match(); }
static NativeResult zero(NativeParseContext&) { return match(); }
static NativeResult unclosed(NativeParseContext& c) { c.start_node(10); c.consume_bytes(1,1); return match(); }
static NativeResult caller_close(NativeParseContext& c) { c.finish_node(); return match(); }
static NativeResult wrong_mode(NativeParseContext& c) { (void)c.peek_token(); return match(); }
static NativeResult read_undeclared(NativeParseContext& c) { (void)c.context_at(0); return mismatch(); }
static NativeResult write_undeclared(NativeParseContext& c) { c.push_context(1); return match(); }
static NativeResult swallow(NativeParseContext& c) {
  try { c.consume_bytes(3,1); } catch (...) {}
  return match();
}
static NativeResult standard_throw(NativeParseContext&) { throw std::runtime_error("synthetic hook error"); }
static NativeResult other_throw(NativeParseContext&) { throw 42; }
static NativeResult invalid_status(NativeParseContext&) { return {static_cast<NativeMatch>(123)}; }
static NativeResult zero_kind(NativeParseContext& c) { c.consume_bytes(1,0); return match(); }
int main() {
  for (auto callback : {overread,beyond,zero,unclosed,caller_close,wrong_mode,
                        read_undeclared,write_undeclared,swallow,standard_throw,other_throw,
                        invalid_status,zero_kind}) {
    Grammar f;
    auto d=descriptor(); d.declared_lookahead_bytes=1;
    f.g.register_native(d,callback);
    auto graph=f.freeze(f.g.choice({f.g.recover(f.g.native({1}),byte_recovery("",2)),f.g.literal("ab")}));
    auto r=parse_full(whole("ab"),graph,Scannerless{1},options());
    failed(r,Status::internal_error,FailureReason::internal_error);
  }
  // Context policy alone permits reads, not writes by a pure callback.
  Grammar read_only;
  auto ro=descriptor(); ro.context=NativeContextPolicy::checkpointed;
  read_only.g.register_native(ro,write_undeclared);
  failed(parse_full(whole("x"),read_only.freeze(read_only.g.native({1})),Scannerless{1},options()),
    Status::internal_error,FailureReason::internal_error);
  // A physical token extending beyond a declared native read bound is never exposed.
  Grammar token;
  auto td=descriptor(1,"bound",NativeInputMode::tokens); td.declared_lookahead_bytes=1;
  auto token_peek=[](NativeParseContext& c)->NativeResult { (void)c.peek_token_text(); return match(); };
  token.g.register_native(td,token_peek);
  auto src=whole("ab");
  std::vector<LexicalElement> elements{{src.snapshot(),{0,2},{5,7,1},ElementClass::token}};
  failed(parse_full(src,token.freeze(token.g.native({1})),TokenInput{elements},options()),
    Status::internal_error,FailureReason::internal_error);
  // Explicit nullable contract permits balanced zero-width success.
  Grammar n;
  auto d=descriptor(); d.may_match_empty=true;
  n.g.register_native(d,zero);
  success(parse_full(whole(""),n.freeze(n.g.native({1})),Scannerless{1},options()));
  // An unbound hook is rejected even in a never-reached alternative.
  Grammar u;
  u.g.register_native(descriptor());
  auto graph=u.freeze(u.g.choice({u.g.literal("ab"),u.g.native({1})}));
  failed(parse_full(whole("ab"),graph,Scannerless{1},options()),
         Status::unsupported_configuration,FailureReason::unsupported_configuration);
}
