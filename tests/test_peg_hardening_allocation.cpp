#include "memo_fixture.hpp"
#include <cstdlib>
#include <new>
using namespace fixture;

// Independent executable only: deterministic one-shot failure of standard
// replaceable scalar/array allocations made inside parse_full.
namespace {
thread_local long countdown=-1;
thread_local std::size_t calls=0;
thread_local bool armed=false, triggered=false;
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void* allocate(std::size_t n) {
  if (armed) {
    ++calls;
    if (countdown==0) { countdown=-1; triggered=true; throw std::bad_alloc{}; }
    if (countdown>0) --countdown;
  }
  if (auto p=std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc{};
}
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void deallocate(void* p) noexcept { std::free(p); }
}
void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void operator delete(void* p) noexcept { deallocate(p); }
void operator delete[](void* p) noexcept { deallocate(p); }
void operator delete(void* p,std::size_t) noexcept { deallocate(p); }
void operator delete[](void* p,std::size_t) noexcept { deallocate(p); }

int main() {
  Grammar f;
  auto& g=f.g;
  auto r=g.declare_rule("atom",{23}); g.enable_memoization(r);
  g.define(r,g.node(40,g.seq({g.literal("a"),g.optional(g.literal("z"))})));
  auto ref=g.ref(r);
  auto graph=f.freeze(g.seq({g.choice({g.seq({ref,g.literal("x")}),g.seq({g.and_predicate(ref),ref})}),
                             g.recover(g.literal("b"),byte_recovery(";",2)),g.literal(";")}));
  const auto source=whole("a!;");
  std::size_t failures=0, bypasses=0;
  for (bool memo : {false,true}) {
    auto cfg=options(); cfg.memo.enabled=memo;
    calls=0; armed=true; countdown=-1;
    auto base=parse_full(source,graph,Scannerless{1},cfg);
    armed=false;
    recovered(base);
    const auto allocations=calls;
    CHECK(allocations>20);
    for (std::size_t i=0;i<allocations;++i) {
      armed=true; triggered=false; countdown=static_cast<long>(i);
      auto result=parse_full(source,graph,Scannerless{1},cfg);
      armed=false; countdown=-1;
      CHECK(triggered);
      if (result.outcome.status==Status::limit_exceeded) {
        failed(result,Status::limit_exceeded,FailureReason::allocation_failure);
        ++failures;
      } else {
        // Cache allocation is optional. Elsewhere allocation failure must
        // abort instead of manufacturing no_match or a partial tree.
        CHECK(memo && result.memo.capacity_skips>0);
        equivalent(base,result);
        ++bypasses;
      }
    }
  }
  CHECK(failures>20 && bypasses>0);
  std::cout<<"allocation sites: "<<failures+bypasses<<", explicit limits: "<<failures
           <<", optional cache bypasses: "<<bypasses<<'\n';
}
