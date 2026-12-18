#include "recovery_fixture.hpp"
using namespace fixture;
int main() {
  Grammar f;
  auto& g=f.g;
  auto rec=g.node(20,g.seq({g.literal("a="),
    g.recover(g.literal("b"),byte_recovery(";",2)),g.literal(";")}));
  auto graph=f.freeze(g.repeat(rec));
  success(parse_full(whole("a=b;a=b;"),graph,Scannerless{1},options()));
  auto weird=std::string("\xEF\xBB\xBF\xFF\0\r\n",7);
  auto content=std::string("a=")+weird+";a=;a=b;";
  auto slice=whole("!"+content+"!").sub_slice({1,content.size()+1});
  auto result=parse_full(slice,graph,Scannerless{1},options());
  recovered(result,2);
  CHECK(result.outcome.token_cursor==0);
  CHECK(result.tree->root_range().begin==1 && result.tree->root_range().end==slice.range().end);
  auto first=RedNode(result.tree).child(0);
  CHECK(first.kind()==20 && first.child(1).is_error() && first.child(1).kind()==80);
  auto error=first.child(1);
  CHECK(error.bytes()==weird && error.range().begin==3 && error.range().end==10);
  CHECK(error.child_count()==8 && error.child(7).is_missing());
  CHECK(error.child(7).range().begin==10 && error.child(7).range().end==10);
  CHECK(error.child(7).leaf().kind().kind==2 && first.child(2).bytes()==";");
  auto second=RedNode(result.tree).child(1).child(1);
  CHECK(second.is_error() && second.child_count()==1 && second.is_missing()==false);
  CHECK(second.child(0).is_missing() && second.range().begin==second.range().end);
  CHECK(!RedNode(result.tree).child(2).child(1).is_error());
  CHECK(result.diagnostics[0].recovery->skipped.end==10);
  CHECK(result.diagnostics[0].recovery->failure_offset==3 && result.diagnostics[0].recovery->inserted_kind==2);
  auto strict=options(); strict.recover_errors=false;
  failed(parse_full(slice,graph,Scannerless{1},strict),Status::no_match,FailureReason::unexpected_input);
  CHECK(result.budget.insertions==2);
  // A declared insertion can handle EOF, even on an empty physical slice.
  Grammar empty;
  auto end=empty.freeze(empty.g.recover(empty.g.literal("x"),byte_recovery("",9)));
  auto zero=parse_full(whole("!").sub_slice({1,1}),end,Scannerless{1},options());
  recovered(zero);
  CHECK(zero.tree->width()==0 && RedNode(zero.tree).child(0).child(0).is_missing());
  CHECK(zero.tree->leaf_range(0).begin==1);
  // A skip-only profile can finish at EOF, but cannot turn a zero-progress
  // sync point into success. The delimiter is not consumed by recovery.
  Grammar skip;
  auto only=skip.g.recover(skip.g.literal("x"),byte_recovery(";"));
  auto skip_graph=skip.freeze(skip.g.seq({only,skip.g.literal(";")}));
  auto skipped=parse_full(whole("qq;"),skip_graph,Scannerless{1},options());
  recovered(skipped);
  CHECK(skipped.budget.insertions==0 && skipped.diagnostics[0].recovery->inserted_kind==0);
  failed(parse_full(whole(";"),skip_graph,Scannerless{1},options()),Status::no_match,FailureReason::unexpected_input);
  Grammar eof;
  auto eof_graph=eof.freeze(eof.g.recover(eof.g.literal("x"),byte_recovery("")));
  recovered(parse_full(whole("bad"),eof_graph,Scannerless{1},options()));
  failed(parse_full(whole(""),eof_graph,Scannerless{1},options()),Status::no_match,FailureReason::unexpected_input);
}
