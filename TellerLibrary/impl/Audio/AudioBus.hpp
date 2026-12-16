#pragma once

#include <span>

namespace Teller {
class Window;
}

namespace Teller::Internal {
// 1周期分の生成と出力
void deliverAudio();

// 48000Hzのステレオ(左右交互)
std::span<const float> generateAudioCycle(int frames);

// windowに接続中の全チャンネルを停止
void stopWindowAudio(const Window *window);

// Windowのデストラクタ用
void disconnectChannels(const Window *window);
} // namespace Teller::Internal
