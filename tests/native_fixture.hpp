#pragma once
#include "recovery_fixture.hpp"
namespace fixture {
inline NativeRuleDescriptor descriptor(std::uint32_t id=1,std::string name="hook",
                                       NativeInputMode mode=NativeInputMode::bytes) {
  NativeRuleDescriptor d;
  d.id={id}; d.stable_name=std::move(name); d.input_mode=mode;
  return d;
}
inline NativeRuleDescriptor stateful(std::uint32_t id=1,std::string name="context",
                                    NativeInputMode mode=NativeInputMode::bytes) {
  auto d=descriptor(id,std::move(name),mode);
  d.context=NativeContextPolicy::checkpointed;
  d.side_effects=NativeSideEffects::transactional;
  return d;
}
inline NativeResult match() { return {NativeMatch::match}; }
inline NativeResult mismatch(std::string expected={}) { return {NativeMatch::no_match,std::move(expected)}; }
}
