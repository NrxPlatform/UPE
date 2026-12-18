#include "native_fixture.hpp"
using namespace fixture;
static NativeResult digits(NativeParseContext& c) {
  CHECK(c.input_mode()==NativeInputMode::bytes);
  auto n=ByteOffset{0};
  while (auto ch=c.peek_byte(n)) {
    if (*ch<'0' || *ch>'9') break;
    ++n;
  }
  if (!n) return mismatch("decimal digits");
  c.start_node(30);
  c.consume_bytes(n,9);
  c.finish_node();
  return match();
}
static NativeResult partially_failed(NativeParseContext& c) {
  c.start_node(31);
  c.consume_bytes(1,8);
  // Ordinary failed native attempt need not close its own speculative node.
  return mismatch("native suffix");
}
int main() {
  Grammar f;
  auto& g=f.g;
  g.register_native(descriptor(),digits);
  auto n=g.native({1});
  auto graph=f.freeze(g.seq({n,g.literal("+"),n}));
  auto r=parse_full(whole("!12+345!").sub_slice({1,7}),graph,Scannerless{1},options());
  success(r);
  auto red=RedNode(r.tree);
  CHECK(red.child_count()==3 && red.child(0).kind()==30 && red.child(2).kind()==30);
  CHECK(red.child(0).child(0).leaf().kind().kind==9 && red.child(0).bytes()=="12");
  CHECK(red.child(0).range().begin==1 && red.child(2).range().end==7);
  auto bad=parse_full(whole("12+x"),graph,Scannerless{1},options());
  failed(bad,Status::no_match,FailureReason::unexpected_input);
  CHECK(bad.outcome.failure->offset==3 && bad.diagnostics[0].message=="expected decimal digits");
  // A native recognizer can fail after emitting a prefix; recovery starts
  // from its original boundary, not the speculative cursor.
  Grammar a;
  a.g.register_native(descriptor(),partially_failed);
  auto partial=a.g.native({1});
  auto rescued=a.freeze(a.g.seq({a.g.recover(partial,byte_recovery(";",2)),a.g.literal(";")}));
  auto repaired=parse_full(whole("xy;"),rescued,Scannerless{1},options());
  recovered(repaired);
  CHECK(repaired.diagnostics[0].recovery->failure_offset==1);
  CHECK(RedNode(repaired.tree).child(0).is_error());
  CHECK(repaired.tree->leaf(0).type()==ElementClass::error && repaired.tree->leaf(0).kind().kind==1);
  // Ordinary branch rollback (including an unclosed native node).
  Grammar b;
  b.g.register_native(descriptor(),partially_failed);
  auto fallback=b.freeze(b.g.choice({b.g.native({1}),b.g.literal("x")}));
  auto good=parse_full(whole("x"),fallback,Scannerless{1},options());
  success(good);
  CHECK(RedNode(good.tree).child_count()==1 && good.tree->leaf(0).kind().kind==1);
}
