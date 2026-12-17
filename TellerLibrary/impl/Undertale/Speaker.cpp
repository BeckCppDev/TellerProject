#include <Teller/Undertale/Speaker.hpp>

#include <Undertale/ModState.hpp>
#include <Undertale/SpeakerState.hpp>

#include <memory>
#include <utility>

namespace Teller {
Speaker::Speaker(AssetPath voice)
    : state_(std::make_unique<Internal::SpeakerState>(voice)) {}

Speaker::Speaker(AssetPath voice, AssetPath face)
    : state_(std::make_unique<Internal::SpeakerState>(voice, face)) {}

// 破棄順対策
Speaker::~Speaker() {
  if (Internal::ModState *mod = Internal::currentModState()) {
    mod->talkBox.forget(this);
  }
}

bool Speaker::isAsterisk() const { return state_->asterisk; }

void Speaker::setAsterisk(bool asterisk) { state_->asterisk = asterisk; }
} // namespace Teller
