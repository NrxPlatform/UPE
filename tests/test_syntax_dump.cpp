#include "upe/syntax_dump.hpp"
#include "check.hpp"
#include <sstream>
using namespace upe;
int main() {
  auto source=SourceSnapshot::create(std::string("\xFF\0\r",3));
  std::vector<LexicalElement> leaves{
    {source,{0,2},{5,7,9},ElementClass::error},
    {source,{2,2},{5,7,8},ElementClass::missing},
    {source,{2,3},{5,7,4},ElementClass::trivia}};
  CstEventBuilder b;
  b.start(100); b.start_error(80); b.leaf(0); b.leaf(1); b.finish(); b.leaf(2); b.finish();
  auto tree=std::make_shared<const FlatGreenTree>(b.build(source,leaves));
  std::ostringstream out;
  dump_tree(out,RedNode(tree));
  CHECK(out.str()=="node kind=100 [0,3)\n"
    "  error-node kind=80 [0,2)\n"
    "    error-leaf kind=5:7:9 [0,2) hex=ff00\n"
    "    missing kind=5:7:8 [2,2) hex=\n"
    "  trivia kind=5:7:4 [2,3) hex=0d\n");
}
