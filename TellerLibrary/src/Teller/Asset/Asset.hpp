#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Asset/Font.hpp>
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

  // フォントと音をまとめて持つ
  // 指定したアセットはこのインスタンスの破棄とともに全て消える
  // 鳴らすにはAudio::subscribe()で購読する
  class Asset
  {
  public:
    // 定数初期化にして、別のcppのグローバル変数の初期化からもfont()を呼べるようにする
    constexpr Asset() noexcept = default;
    virtual ~Asset();

    Asset(const Asset&) = delete;
    Asset& operator=(const Asset&) = delete;

    // フォントを指定する
    // ファイルはFont::load()か文の最初のshow()で読む
    // 相対パスは実行ファイルの隣、font()を書いたcppの位置の順に探す
    // 同じパスは同じフォントを指す
    virtual Font font(AssetPath path);
    virtual Font font(FontConfig config);

    // 音を指定する
    // ファイルはSound::load()か最初のSound::play()で読む
    // パスの扱いはfont()と同じ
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
