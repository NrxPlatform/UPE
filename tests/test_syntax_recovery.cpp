#include "upe/cst_builder.hpp"
#include "check.hpp"
using namespace upe;
int main() {
  auto source=SourceSnapshot::create(std::string("!\xFF\0!",4),"tree",19);
  SourceSlice slice(source,{1,3});
  auto tree=[&] {
    std::vector<LexicalElement> elements{
      {source,{1,2},{3,4,5},ElementClass::error},
      {source,{2,2},{3,4,6},ElementClass::missing},
      {source,{2,3},{3,4,7},ElementClass::token}};
    CstEventBuilder b;
    b.start(10); auto mark=b.checkpoint(); b.start_error(11); b.finish(); b.rollback(mark);
    b.start_error(80); b.leaf(0); b.leaf(1); b.finish(); b.leaf(2); b.finish();
    return std::make_shared<const FlatGreenTree>(b.build_slice(slice,elements));
  }();
  CHECK(tree->root_range().begin==1 && tree->root_range().end==3);
  CHECK(tree->reconstruct()==std::string("\xFF\0",2));
  CHECK(tree->leaf(1).synthetic() && tree->leaf_range(1).begin==2 && tree->leaf_range(1).end==2);
  RedNode red(tree);
  CHECK(!red.parent() && !red.child_index() && !red.is_error());
  auto children=red.children();
  CHECK(children.size()==2 && children[0].is_error() && children[1].range().begin==2);
  auto missing=children[0].child(1);
  CHECK(missing.is_missing() && !missing.is_error() && missing.bytes().empty());
  CHECK(missing.child_index()==1 && missing.parent()->kind()==80);
  CHECK(missing.parent()->parent()->kind()==10);
  auto leaf=children[0].child(0).leaf();
  CHECK(leaf.type()==ElementClass::error && leaf.kind().language==3 && leaf.kind().revision==4);
  tree.reset(); source.reset();
  CHECK(missing.snapshot()->revision()==19 && leaf.bytes()==std::string_view("\xFF",1));
  bool rejected=false;
  try { (void)red.leaf(); } catch(const std::logic_error&) { rejected=true; }
  CHECK(rejected);
  // The error marker must not be accepted on a non-start event.
  auto snapshot=missing.snapshot();
  std::vector<LexicalElement> leaves{{snapshot,{1,3},{3,4,1},ElementClass::token}};
  std::vector<CstEvent> events{CstEvent::start(1),CstEvent::leaf(0),CstEvent::finish()};
  events[1].error_node=true;
  rejected=false;
  try { (void)FlatGreenTree::build_slice(slice,leaves,events); }
  catch (const std::invalid_argument&) { rejected=true; }
  CHECK(rejected);
}
