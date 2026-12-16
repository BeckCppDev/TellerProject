include(FetchContent)

set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)

# ティアリング防止
set(HAVE_DXGI1_5_H OFF)

FetchContent_Declare(SDL3
  URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.zip
  URL_HASH SHA256=9cd42377704398796071b8597cd7e21da254a43bad98c4199739647adc13fa6f
  SYSTEM
)
FetchContent_MakeAvailable(SDL3)

# ライセンス表記の回避
block()
  set(BUILD_SHARED_LIBS OFF)
  set(SDLMIXER_VENDORED OFF)
  set(SDLMIXER_TESTS OFF)
  set(SDLMIXER_EXAMPLES OFF)
  set(SDLMIXER_INSTALL OFF)

  set(SDLMIXER_WAVE ON)
  set(SDLMIXER_AIFF OFF)
  set(SDLMIXER_VOC OFF)
  set(SDLMIXER_AU OFF)

  set(SDLMIXER_VORBIS_STB ON)
  set(SDLMIXER_VORBIS_VORBISFILE OFF)
  set(SDLMIXER_VORBIS_TREMOR OFF)

  set(SDLMIXER_MP3 ON)
  set(SDLMIXER_MP3_DRMP3 ON)
  set(SDLMIXER_MP3_MPG123 OFF)

  set(SDLMIXER_FLAC ON)
  set(SDLMIXER_FLAC_DRFLAC ON)
  set(SDLMIXER_FLAC_LIBFLAC OFF)

  set(SDLMIXER_OPUS OFF)
  set(SDLMIXER_MIDI OFF)
  set(SDLMIXER_MOD OFF)
  set(SDLMIXER_GME OFF)
  set(SDLMIXER_WAVPACK OFF)

  # 更新時は追加されたデコーダーの確認が必要
  FetchContent_Declare(SDL3_mixer
    URL https://github.com/libsdl-org/SDL_mixer/releases/download/release-3.2.4/SDL3_mixer-3.2.4.zip
    URL_HASH SHA256=bbf0173861d5ee66555605435d4f423261d228649cb03dcb6cf3d24063683625
    SYSTEM
  )
  FetchContent_MakeAvailable(SDL3_mixer)
endblock()

# MIT Licenseの表記が必要
FetchContent_Declare(imgui
  URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.zip
  URL_HASH SHA256=46995be2b3185c6132491673635945b0b18b22a4d28f31ef0e6f331ac165a267
  SYSTEM
)
FetchContent_MakeAvailable(imgui)

# SDL3のヒントの書き換え回避
add_library(teller_imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
)
target_include_directories(teller_imgui SYSTEM
  PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_compile_definitions(teller_imgui
  PUBLIC
    IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    IMGUI_DISABLE_WIN32_FUNCTIONS # クリップボードとIME
)
target_link_libraries(teller_imgui PRIVATE SDL3::SDL3)
