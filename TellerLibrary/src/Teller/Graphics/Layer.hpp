#pragma once

#include <concepts>
#include <memory>

namespace Teller {
class Image;
class Text;
class Window;

namespace Internal {
struct LayerState;
}

// 描画レイヤー(作成順に奥から)
// cppをまたぐグローバル変数の作成順は不定
class Layer {
public:
  explicit Layer(const Window &window);
  virtual ~Layer();

  Layer(const Layer &) = delete;
  Layer &operator=(const Layer &) = delete;

  // 下にあるほど手前(falseなら後に描画したほど手前)
  [[nodiscard]] virtual bool isSortByY() const;
  virtual void setSortByY(bool sort);
  // boolの誤渡し防止
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setSortByY(T) = delete;

private:
  friend class Image;
  friend class Text;

  std::shared_ptr<Internal::LayerState> state_; // 画像と文はweak_ptrで参照
};
} // namespace Teller
