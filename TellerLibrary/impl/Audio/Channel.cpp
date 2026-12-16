#include <Teller/Audio/Channel.hpp>

#include <Audio/AudioState.hpp>
#include <Units/OctavesToPercent.hpp>

#include <vector>

namespace Teller {
// windowの参照禁止(初期化順対策)
Channel::Channel(const Window &window)
    : state_(std::make_shared<Internal::ChannelState>(window)) {}

Channel::~Channel() = default;

double Channel::getVolume() const { return state_->settings.volume; }

Change Channel::setVolume(double percent) {
  static bool warned = false;
  if (!Internal::clampToRange(percent, 0.0, 100.0, warned,
                              "Teller::Channel: setVolume", "")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.volumeTransition, percent);
}

bool Channel::isMuted() const { return state_->settings.muted; }

void Channel::setMute(bool muted) { state_->settings.muted = muted; }

double Channel::getSpeed() const { return state_->settings.speed; }

SpeedChange Channel::setSpeed(double percent) {
  static bool warned = false;
  if (!Internal::clampRate(percent, warned, "Teller::Channel: setSpeed")) {
    return SpeedChange(std::vector<Internal::Transition *>{},
                       std::vector<bool *>{}, 0.0);
  }
  return SpeedChange({&state_->settings.speedTransition},
                     {&state_->settings.keepPitch}, percent);
}

double Channel::getPitch() const { return state_->settings.pitch; }

Change Channel::setPitch(double percent) {
  static bool warned = false;
  if (!Internal::clampRate(percent, warned, "Teller::Channel: setPitch")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.pitchTransition, percent);
}

Change Channel::setPitch(Octaves octaves) {
  return setPitch(Internal::percentOf(octaves));
}

double Channel::getPan() const { return state_->settings.pan; }

Change Channel::setPan(double position) {
  static bool warned = false;
  if (!Internal::clampToRange(position, Internal::minPan, Internal::maxPan,
                              warned, "Teller::Channel: setPan", "")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.panTransition, position);
}

double Channel::getLowPass() const { return state_->settings.lowPass; }

Change Channel::setLowPass(double hertz) {
  static bool warned = false;
  if (!Internal::clampToRange(hertz, Internal::minFilterHertz,
                              Internal::maxFilterHertz, warned,
                              "Teller::Channel: setLowPass", " Hz")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.lowPassTransition, hertz);
}

void Channel::setLowPass(NoLimit) {
  state_->settings.lowPassTransition.setNow(0.0);
}

double Channel::getHighPass() const { return state_->settings.highPass; }

Change Channel::setHighPass(double hertz) {
  static bool warned = false;
  if (!Internal::clampToRange(hertz, Internal::minFilterHertz,
                              Internal::maxFilterHertz, warned,
                              "Teller::Channel: setHighPass", " Hz")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.highPassTransition, hertz);
}

void Channel::setHighPass(NoLimit) {
  state_->settings.highPassTransition.setNow(0.0);
}

double Channel::getDelayTime() const { return state_->settings.delayTime; }

Change Channel::setDelayTime(Seconds time) {
  double seconds = time.value();
  static bool warned = false;
  if (!Internal::clampToRange(seconds, Internal::minDelaySeconds,
                              Internal::maxDelaySeconds, warned,
                              "Teller::Channel: setDelayTime", " sec")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.delayTimeTransition, seconds);
}

double Channel::getDelayFeedback() const {
  return state_->settings.delayFeedback;
}

Change Channel::setDelayFeedback(double percent) {
  static bool warned = false;
  if (!Internal::clampToRange(percent, 0.0, 100.0, warned,
                              "Teller::Channel: setDelayFeedback", "")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.delayFeedbackTransition, percent);
}

double Channel::getReverbSize() const { return state_->settings.reverbSize; }

Change Channel::setReverbSize(double percent) {
  static bool warned = false;
  if (!Internal::clampToRange(percent, 0.0, 100.0, warned,
                              "Teller::Channel: setReverbSize", "")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.reverbSizeTransition, percent);
}

double Channel::getReverbMix() const { return state_->settings.reverbMix; }

Change Channel::setReverbMix(double percent) {
  static bool warned = false;
  if (!Internal::clampToRange(percent, 0.0, 100.0, warned,
                              "Teller::Channel: setReverbMix", "")) {
    return Change(std::vector<Internal::Transition *>{}, 0.0);
  }
  return Change(state_->settings.reverbMixTransition, percent);
}
} // namespace Teller
