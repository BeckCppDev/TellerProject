#include <Teller/Audio/Channel.hpp>

#include <Audio/AudioState.hpp>
#include <Units/OctavesToPercent.hpp>

#include <SDL3/SDL.h>

#include <vector>

namespace Teller
{
  // グローバル変数の初期化から呼ばれるので、つなぐウインドウの参照を保存するだけにする
  Channel::Channel(const Window& window)
    : state_(std::make_shared<Internal::ChannelState>(window))
  {
  }

  Channel::~Channel() = default;

  double Channel::getVolume() const
  {
    return state_->settings.volume;
  }

  Change Channel::setVolume(double percent)
  {
    // NaNも弾くよう、範囲内かどうかを否定する形で比べる
    if (!(percent >= 0.0 && percent <= 100.0))
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Channel: setVolume() needs a value from 0 to 100, but %g was given, so nothing is changed", percent);
      }
#endif
      return Change(std::vector<Internal::Transition*>{}, 0.0);
    }
    return Change(state_->settings.volumeTransition, percent);
  }

  bool Channel::isMuted() const
  {
    return state_->settings.muted;
  }

  void Channel::setMute(bool muted)
  {
    state_->settings.muted = muted;
  }

  double Channel::getSpeed() const
  {
    return state_->settings.speed;
  }

  SpeedChange Channel::setSpeed(double percent)
  {
    static bool warned = false;
    if (!Internal::acceptsRate(percent, warned, "Teller::Channel: setSpeed()"))
    {
      return SpeedChange(std::vector<Internal::Transition*>{}, std::vector<bool*>{}, 0.0);
    }
    return SpeedChange({ &state_->settings.speedTransition }, { &state_->settings.keepPitch }, percent);
  }

  double Channel::getPitch() const
  {
    return state_->settings.pitch;
  }

  Change Channel::setPitch(double percent)
  {
    static bool warned = false;
    if (!Internal::acceptsRate(percent, warned, "Teller::Channel: setPitch()"))
    {
      return Change(std::vector<Internal::Transition*>{}, 0.0);
    }
    return Change(state_->settings.pitchTransition, percent);
  }

  Change Channel::setPitch(Octaves octaves)
  {
    return setPitch(Internal::percentOf(octaves));
  }
}
