add_library(TellerLibrary STATIC)

target_sources(TellerLibrary
  PUBLIC
    FILE_SET HEADERS
    BASE_DIRS src
    FILES
      src/Teller.hpp
      src/Teller/Asset/AssetEmbedding.hpp
      src/Teller/Asset/AssetPath.hpp
      src/Teller/Audio/Audio.hpp
      src/Teller/Audio/Channel.hpp
      src/Teller/Audio/SpeedChange.hpp
      src/Teller/Graphics/Image.hpp
      src/Teller/Graphics/Layer.hpp
      src/Teller/Input/ButtonState.hpp
      src/Teller/Input/Input.hpp
      src/Teller/Input/Keyboard.hpp
      src/Teller/Log/Log.hpp
      src/Teller/Loop/LoopCtrl.hpp
      src/Teller/Random/Randomizer.hpp
      src/Teller/Smooth/Change.hpp
      src/Teller/Smooth/Easing.hpp
      src/Teller/System/System.hpp
      src/Teller/Text/Font.hpp
      src/Teller/Text/Text.hpp
      src/Teller/Undertale/Mod.hpp
      src/Teller/Undertale/Speaker.hpp
      src/Teller/Undertale/Talk.hpp
      src/Teller/Units/Anchor.hpp
      src/Teller/Units/Color.hpp
      src/Teller/Units/Degrees.hpp
      src/Teller/Units/FramesPerSecond.hpp
      src/Teller/Units/Instant.hpp
      src/Teller/Units/LettersPerSecond.hpp
      src/Teller/Units/Literals.hpp
      src/Teller/Units/NoLimit.hpp
      src/Teller/Units/Number.hpp
      src/Teller/Units/Octaves.hpp
      src/Teller/Units/Pixels.hpp
      src/Teller/Units/Time.hpp
      src/Teller/Window/Window.hpp
)

target_sources(TellerLibrary
  PRIVATE
    impl/Asset/AssetFiles.cpp
    impl/Asset/AssetFiles.hpp
    impl/Audio/Audio.cpp
    impl/Audio/AudioBus.hpp
    impl/Audio/AudioEngine.cpp
    impl/Audio/AudioState.hpp
    impl/Audio/Channel.cpp
    impl/Audio/EffectStage.cpp
    impl/Audio/EffectStage.hpp
    impl/Audio/PitchShifter.cpp
    impl/Audio/PitchShifter.hpp
    impl/Audio/PitchStage.cpp
    impl/Audio/PitchStage.hpp
    impl/Audio/RealFft.cpp
    impl/Audio/RealFft.hpp
    impl/Audio/SpeedChange.cpp
    impl/Graphics/DrawBus.cpp
    impl/Graphics/DrawBus.hpp
    impl/Graphics/Image.cpp
    impl/Graphics/ImageState.hpp
    impl/Graphics/Layer.cpp
    impl/Graphics/LayerState.hpp
    impl/Input/Input.cpp
    impl/Input/InputBus.hpp
    impl/Input/InputState.hpp
    impl/Input/Keyboard.cpp
    impl/Log/Log.cpp
    impl/Log/LogBus.hpp
    impl/Log/LogState.hpp
    impl/Log/LogWindow.cpp
    impl/Log/LogWindow.hpp
    impl/Loop/ClockInternal.hpp
    impl/Loop/LoopCtrl.cpp
    impl/Random/Randomizer.cpp
    impl/Smooth/Change.cpp
    impl/Smooth/Transition.cpp
    impl/Smooth/Transition.hpp
    impl/System/EventPump.hpp
    impl/System/WindowMove.hpp
    impl/Text/Font.cpp
    impl/Text/FontFile.cpp
    impl/Text/FontFile.hpp
    impl/Text/FontState.hpp
    impl/Text/Text.cpp
    impl/Text/TextLayout.cpp
    impl/Text/TextMarkup.cpp
    impl/Text/TextMarkup.hpp
    impl/Text/TextState.hpp
    impl/Undertale/Mod.cpp
    impl/Undertale/ModState.hpp
    impl/Undertale/Speaker.cpp
    impl/Undertale/SpeakerState.hpp
    impl/Undertale/Talk.cpp
    impl/Undertale/TalkBox.cpp
    impl/Undertale/TalkBox.hpp
    impl/Undertale/TalkState.hpp
    impl/Units/ColorAccess.hpp
    impl/Units/OctavesToPercent.hpp
    impl/Units/TruncatedPixels.hpp
    impl/Window/Window.cpp
    impl/Window/WindowInternal.hpp
    third_party/freeverb/freeverb.cpp
    third_party/freeverb/freeverb.hpp
)
target_include_directories(TellerLibrary PRIVATE impl)

if(WIN32)
  target_sources(TellerLibrary
    PRIVATE
      impl/System/Windows/EventPump.cpp
      impl/System/Windows/System.cpp
      impl/System/Windows/WindowMove.cpp
  )
  target_link_libraries(TellerLibrary PRIVATE dwmapi user32)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(TellerLibrary
    PRIVATE
      impl/System/Linux/EventPump.cpp
      impl/System/Linux/System.cpp
      impl/System/Linux/WindowMove.cpp
  )
else()
  message(FATAL_ERROR "TellerLibrary needs Windows or Linux")
endif()

# third_party/の警告の抑制
target_include_directories(TellerLibrary SYSTEM PRIVATE third_party)

target_compile_features(TellerLibrary PUBLIC cxx_std_20)

target_link_libraries(TellerLibrary
  PRIVATE
    SDL3::SDL3
    SDL3_mixer::SDL3_mixer
    teller_imgui # Log無効時は未リンク
    teller_project_options
)

add_subdirectory(tools/AssetEmbedder)
include(cmake/EmbedAssets.cmake)
