#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Asset/Sound.hpp>

#include <memory>

namespace Teller
{
  namespace Internal
  {
    struct AssetState;

    // constexprのコンストラクタが不完全型の破棄を要求しないようにする
    struct AssetStateDeleter
    {
      void operator()(AssetState* state) const noexcept;
    };
  }

  // 音をまとめて持つ
  // 指定したアセットはこのインスタンスの破棄とともに全て消える
  // 鳴らすにはAudio::subscribe()で購読する
  class Asset
  {
  public:
    // 定数初期化にして、別のcppのグローバル変数の初期化からもaudio()を呼べるようにする
    constexpr Asset() noexcept = default;
    virtual ~Asset();

    Asset(const Asset&) = delete;
    Asset& operator=(const Asset&) = delete;

    // 音を指定する
    // ファイルはSound::load()か最初のSound::play()で読む
    // 相対パスは実行ファイルの隣、audio()を書いたcppの位置の順に探す
    // 同じパスは同じ音を指す
    virtual Sound audio(AssetPath path);
    virtual Sound audio(SoundConfig config);

    // このAssetの音へのplay()を確定する
    // 確定しなかったplay()は鳴らない
    virtual void update();

  private:
    Internal::AssetState& state();

    std::unique_ptr<Internal::AssetState, Internal::AssetStateDeleter> state_;
  };
}
