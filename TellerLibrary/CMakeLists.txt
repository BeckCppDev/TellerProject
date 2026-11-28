add_library(TellerLibrary STATIC)

# src/は公開ヘッダー
target_sources(TellerLibrary
  PUBLIC
    FILE_SET HEADERS
    BASE_DIRS src
    FILES
      src/Teller.hpp
      src/Teller/Asset/Asset.hpp
      src/Teller/Asset/AssetPath.hpp
      src/Teller/Asset/Font.hpp
      src/Teller/Asset/Image.hpp
      src/Teller/Asset/Sound.hpp
      src/Teller/Audio/Audio.hpp
      src/Teller/Input/ButtonState.hpp
      src/Teller/Input/Input.hpp
      src/Teller/Loop/LoopController.hpp
      src/Teller/Loop/Quit.hpp
      src/Teller/Loop/Timer.hpp
      src/Teller/Random/Randomizer.hpp
      src/Teller/Smooth/Change.hpp
      src/Teller/Smooth/Easing.hpp
      src/Teller/Smooth/Progress.hpp
      src/Teller/Units/Anchor.hpp
      src/Teller/Units/Color.hpp
      src/Teller/Units/Degrees.hpp
      src/Teller/Units/FramesPerSecond.hpp
      src/Teller/Units/LettersPerSecond.hpp
      src/Teller/Units/Literals.hpp
      src/Teller/Units/Number.hpp
      src/Teller/Units/Pixels.hpp
      src/Teller/Units/Position.hpp
      src/Teller/Units/Time.hpp
      src/Teller/Window/Window.hpp
)

# impl/は実装と内部用のヘッダー
target_sources(TellerLibrary
  PRIVATE
    impl/Asset/Asset.cpp
    impl/Asset/AssetFiles.hpp
    impl/Asset/Font.cpp
    impl/Asset/FontData.hpp
    impl/Audio/Audio.cpp
    impl/Audio/AudioBus.cpp
    impl/Audio/AudioBus.hpp
    impl/Audio/Sound.cpp
    impl/Graphics/DrawBus.cpp
    impl/Graphics/DrawBus.hpp
    impl/Input/Input.cpp
    impl/Input/InputBus.hpp
    impl/Loop/ClockInternal.hpp
    impl/Loop/LoopController.cpp
    impl/Loop/Quit.cpp
    impl/Loop/Timer.cpp
    # 利用者がmain()を書かなかったときだけ取り込まれる
    impl/Main/Main.cpp
    impl/Random/Randomizer.cpp
    impl/Smooth/Change.cpp
    impl/Smooth/SmoothRate.cpp
    impl/Smooth/SmoothRate.hpp
    impl/Smooth/Transition.cpp
    impl/Smooth/Transition.hpp
    impl/Text/FontFile.cpp
    impl/Text/FontFile.hpp
    impl/Text/TextMarkup.cpp
    impl/Text/TextMarkup.hpp
    impl/Units/TruncatedPixels.hpp
    impl/Window/Window.cpp
    impl/Window/WindowInternal.hpp
)
target_include_directories(TellerLibrary PRIVATE impl)

# third_party/はライブラリの中からだけ使い、警告を出さない
target_include_directories(TellerLibrary SYSTEM PRIVATE third_party)

target_compile_features(TellerLibrary PUBLIC cxx_std_20)

target_link_libraries(TellerLibrary
  PRIVATE
    SDL3::SDL3
    SDL3_mixer::SDL3_mixer
    teller_project_options
)
