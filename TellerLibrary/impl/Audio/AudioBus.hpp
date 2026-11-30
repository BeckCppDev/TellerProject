#pragma once

#include <span>

namespace Teller
{
  class Window;
}

// LoopCtrlとWindowから音声を動かす入口
// 音はLoopCtrl::update()のたびに1周期分ずつ作って出力機器へ送る
namespace Teller::Internal
{
  // LoopCtrl::update()が呼ぶ
  // 1周期分の音を作って出力機器へ送る
  // 長さは実時間ではなくlogicのfpsで決まるので、作る音は決定的になる
  void deliverAudio();

  // 1周期分の音を作り、鳴り終わった再生を消す
  // 戻り値は48000Hzのステレオで、左右を交互に並べる
  // 出力機器には送らない
  std::span<const float> generateAudioCycle(int frames);

  // Windowが閉じるときに、バツを押したときの設定がCloseBehavior::quitなら呼ばれる
  // windowにつないだチャンネルで鳴っている全ての音を止める
  void stopWindowAudio(const Window* window);

  // Windowのデストラクタが呼ぶ
  // チャンネルが消えたWindowのアドレスを持ち続けないよう切り離す
  void disconnectChannels(const Window* window);
}
