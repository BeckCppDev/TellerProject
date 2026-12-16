add_executable(TellerAssetEmbedder EXCLUDE_FROM_ALL
  main.cpp
  AssetScanner.cpp
  AssetScanner.hpp
  CompileCommands.cpp
  CompileCommands.hpp
  EmbeddedSource.cpp
  EmbeddedSource.hpp
)

# AssetEmbedding.hpp用
target_include_directories(TellerAssetEmbedder PRIVATE ../../src)
target_compile_features(TellerAssetEmbedder PRIVATE cxx_std_20)
target_link_libraries(TellerAssetEmbedder PRIVATE teller_project_options)
