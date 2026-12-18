#include "upe/parse_contract.hpp"
#include "check.hpp"
#include <type_traits>
using namespace upe::parse;
static_assert(!std::is_copy_constructible_v<SessionContracts>);
int main() {
  SessionContracts session;
  session.set_lexer_state({3,{1},{0}});
  session.push_context(21);
  session.begin_choice();
  session.commit_choice();
  auto original=session.checkpoint();
  session.record_failure(3,"outside");
  auto expectation=session.take_expectations();
  session.advance(1);
  session.commit_choice();
  CHECK(session.current_choice_cut_count()==2);
  session.set_lexer_state({5,{1,2},{0,4}});
  session.push_context(22);
  session.diagnose({});
  session.emit(upe::CstEvent::start(1));
  session.begin_choice();
  session.commit_choice();
  session.record_failure(12,"inside");
  session.restore(original);
  session.restore_expectations(std::move(expectation));
  CHECK(session.choice_depth()==1 && session.current_choice_cut_count()==1);
  CHECK(session.current_choice_committed());
  CHECK(session.cursor()==0 && (session.lexer_state()==LexerState{3,{1},{0}}));
  CHECK((session.context()==std::vector<std::uint64_t>{21}));
  CHECK(session.diagnostics().empty() && session.events().empty());
  CHECK(session.budget().diagnostics==1 && session.budget().events==1);
  CHECK(session.farthest_failure()->byte_offset==3);
  CHECK(session.farthest_failure()->expected.front()=="outside");
  session.end_choice();
  CHECK(session.choice_depth()==0 && session.current_choice_cut_count()==0);
}
