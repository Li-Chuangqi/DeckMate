if(NOT CMAKE_BUILD_EARLY_EXPANSION)
  set(HACHI_UPSTREAM "${CMAKE_CURRENT_LIST_DIR}/../../../firmware/components/hachi_wamr")
  include("${HACHI_UPSTREAM}/wamr-options.cmake")
  set(WAMR_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../.deps/wasm-micro-runtime-47c7c85ac21f240a878026af603e032065d183fb")
  if(NOT EXISTS "${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake")
    message(FATAL_ERROR "Prepare pinned WAMR with tools/fetch_wamr.py")
  endif()
  set(WAMR_BUILD_TARGET XTENSA)
  set(WAMR_BUILD_PLATFORM esp-idf)
  include("${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake")
  list(APPEND wamr_sources ${WAMR_RUNTIME_LIB_SOURCE} ${PLATFORM_SHARED_SOURCE})
  list(REMOVE_DUPLICATES wamr_sources)
  # HachimoDock's import whitelist exposes no WASI filesystem. IDF 6 removed
  # several POSIX *at wrappers; do not compile that unused WASI platform unit.
  list(FILTER wamr_sources EXCLUDE REGEX "/espidf_file\\.c$")
endif()
idf_component_register(
  SRCS "../../../firmware/components/hachi_wamr/hachi_runtime.c" ${wamr_sources}
  INCLUDE_DIRS "../../../firmware/components/hachi_wamr" "${IWASM_DIR}/include"
  REQUIRES pthread lwip esp_timer)
target_compile_definitions(${COMPONENT_LIB} PUBLIC PET_P4_WASM_AUDIO=1)
target_compile_options(${COMPONENT_LIB} PRIVATE "-Wno-format" "-Os" "-include" "sys/stat.h")
