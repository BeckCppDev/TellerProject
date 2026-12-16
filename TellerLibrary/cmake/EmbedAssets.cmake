# リリースビルドへのアセットの埋め込み
function(teller_embed_assets target)
  # 構成が1つのcompile_commands.jsonが必須
  if(NOT CMAKE_GENERATOR MATCHES "Ninja|Makefiles" OR CMAKE_CONFIGURATION_TYPES)
    message(FATAL_ERROR "teller_embed_assets() needs Ninja or Makefiles, not ${CMAKE_GENERATOR}")
  endif()

  set(base "${CMAKE_CURRENT_BINARY_DIR}/${target}_assets")
  set(generated "${base}/generated")
  set(outputs "${generated}/TellerEmbeddedAssets.hpp")
  set(shards "")
  foreach(index RANGE 15) # EmbeddedSource.hppのshardCountと同数
    string(LENGTH "${index}" digits)
    if(digits EQUAL 1)
      set(index "0${index}")
    endif()
    list(APPEND shards "${generated}/TellerEmbeddedData${index}.cpp")
  endforeach()
  list(APPEND outputs ${shards})

  set_target_properties(${target} PROPERTIES EXPORT_COMPILE_COMMANDS ON)

  # 毎回実行(更新は変更分のみ)
  add_custom_target(${target}_embed_assets
    COMMAND TellerAssetEmbedder
      --compile-commands "${CMAKE_BINARY_DIR}/compile_commands.json"
      --target "${target}"
      --root "${CMAKE_SOURCE_DIR}"
      --work "${base}/work"
      --output-dir "${generated}"
    BYPRODUCTS ${outputs}
    COMMENT "Collecting assets for ${target}"
    VERBATIM
  )
  add_dependencies(${target} ${target}_embed_assets)

  # AssetPath.hpp用
  target_include_directories(${target} PRIVATE "${generated}")
  target_sources(${target} PRIVATE ${shards})

  # 未使用データの除去
  if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set_source_files_properties(${shards} PROPERTIES COMPILE_OPTIONS "/Gw")
    # RelWithDebInfo用
    target_link_options(${target} PRIVATE "$<$<NOT:$<CONFIG:Debug>>:/OPT:REF>")
  else()
    set_source_files_properties(${shards} PROPERTIES COMPILE_OPTIONS "-fdata-sections")
    target_link_options(${target} PRIVATE "$<$<NOT:$<CONFIG:Debug>>:LINKER:--gc-sections>")
  endif()
endfunction()
