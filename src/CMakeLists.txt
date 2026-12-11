cmake_minimum_required(VERSION 4.2.5)

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
  # Set before project() and dependencies so all Windows targets share the CRT.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
project(np VERSION 1.3.0 LANGUAGES CXX)
include(cmake/ToolchainReport.cmake)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER support/generated)

if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Windows|Darwin)$")
  message(FATAL_ERROR "np supports Windows and macOS targets only")
endif()
if(WIN32 AND NOT CMAKE_CXX_COMPILER_ID MATCHES "^(MSVC|Clang)$")
  message(FATAL_ERROR "np requires Windows with MSVC or GNU-style Clang")
endif()
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND
   NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
  message(FATAL_ERROR "Use clang++ with the GNU-style frontend")
endif()
if(APPLE AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
  message(FATAL_ERROR "The macOS build requires AppleClang")
endif()
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build configuration" FORCE)
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Diagnostics)
include(Hardening)
include(Sanitizers)
include(Coverage)
include(ProjectIdentity)
np_configure_sanitizers()

function(np_apply_checks target)
  target_compile_features("${target}" PRIVATE cxx_std_23)
  np_apply_diagnostics("${target}")
  np_apply_hardening("${target}")
  np_apply_sanitizers("${target}")
  np_apply_coverage("${target}")
  if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options("${target}" PRIVATE /utf-8)
  endif()
endfunction()

# link.exe and lld-link merge manifest sources; a resource here would duplicate ID 1.
function(np_embed_manifest target)
  if(NOT WIN32)
    return()
  endif()
  add_dependencies("${target}" np_project_identity)
  if(CMAKE_CXX_COMPILER_LINKER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_sources("${target}" PRIVATE "${PROJECT_BINARY_DIR}/generated/np.manifest")
  else()
    target_sources("${target}" PRIVATE "${PROJECT_SOURCE_DIR}/np.rc")
    target_include_directories("${target}" PRIVATE "${PROJECT_BINARY_DIR}/generated")
  endif()
endfunction()
# Every configuration compiles the generated VERSIONINFO resource.
if(WIN32)
  enable_language(RC)
  set(_np_clipboard_sources clipboard_windows.cpp clipboard_windows_conversion.h)
  set(_np_clipboard_library user32)
  set(_np_output_sources path_output_windows.cpp path_conversion.h
    path_conversion.cpp shell_detection.h shell_detection.cpp)
  set(_np_stream_platform_source stream_platform_windows.cpp)
else()
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 23)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
  set(CMAKE_OBJCXX_EXTENSIONS OFF)
  find_library(_np_clipboard_library AppKit REQUIRED)
  set(_np_clipboard_sources clipboard_macos_private.h clipboard_macos.mm)
  set(_np_output_sources path_output_macos.cpp mac_path_conversion.h
    mac_path_conversion.cpp url_codec.h url_codec.cpp shell_literal.h
    shell_literal.cpp)
  set(_np_stream_platform_source stream_platform_macos.cpp)
endif()

set(_np_product_sources main.cpp application.h application.cpp clipboard.h ${_np_clipboard_sources}
  path_output.h path_contracts.h ${_np_output_sources}
  standard_streams.h standard_streams.cpp stream_failure.h stream_platform.h
  ${_np_stream_platform_source} utf8.h utf8.cpp)
add_executable(np_exe ${_np_product_sources})
target_link_libraries(np_exe PRIVATE "${_np_clipboard_library}")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${_np_product_sources})
set_target_properties(np_exe PROPERTIES OUTPUT_NAME np)
np_apply_checks(np_exe)
np_add_project_identity(np_exe)
np_embed_manifest(np_exe)

option(BUILD_TESTING "Build and register tests" ON)
if(BUILD_TESTING)
  enable_testing()
  include(FetchContent)
  include(DependencySource)
  set(_catch2_commit 08092139210881f01a34e60c5f2fd6afa0ea4024)
  np_select_dependency_source(
    NAME Catch2 VERSION 3.16.1 COMMIT "${_catch2_commit}"
    UPSTREAM https://github.com/catchorg/Catch2.git
    CACHE_REPOSITORY catch2.git OUTPUT _catch2_repository)
  set(CMAKE_FOLDER support/generated)
  FetchContent_Declare(Catch2
    GIT_REPOSITORY "${_catch2_repository}"
    GIT_TAG "${_catch2_commit}"
    GIT_SHALLOW FALSE
    SYSTEM EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(Catch2)
  np_report_dependency_source(Catch2 "${catch2_SOURCE_DIR}")
  foreach(dependency IN ITEMS Catch2 Catch2WithMain)
    set_property(TARGET "${dependency}" PROPERTY FOLDER support/dependencies)
    np_apply_sanitizers("${dependency}")
  endforeach()

  set(CMAKE_FOLDER support/tests)
  function(np_add_clipboard_app_test target suite)
    add_executable(${target} tests/clipboard_tests.cpp application.cpp
      clipboard.h utf8.cpp ${ARGN})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
      "${CMAKE_CURRENT_BINARY_DIR}/generated")
    add_dependencies(${target} np_project_identity)
    target_link_libraries(${target} PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(${target})
    np_embed_manifest(${target})
    add_test(NAME ${suite} COMMAND ${target})
  endfunction()

  np_add_clipboard_app_test(np_clipboard_tests clipboard_application ${_np_output_sources})
  np_add_clipboard_app_test(np_clipboard_unexpected_tests clipboard_unexpected
    tests/clipboard_throwing_converter.cpp)
  target_compile_definitions(np_clipboard_unexpected_tests PRIVATE NP_TEST_THROWING_CONVERTER)

  if(WIN32)
    add_executable(np_clipboard_windows_tests tests/clipboard_windows_tests.cpp
      clipboard.h ${_np_clipboard_sources})
    target_include_directories(np_clipboard_windows_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_clipboard_windows_tests PRIVATE Catch2::Catch2WithMain "${_np_clipboard_library}")
    np_apply_checks(np_clipboard_windows_tests)
    np_embed_manifest(np_clipboard_windows_tests)
    add_test(NAME clipboard_windows COMMAND np_clipboard_windows_tests)

    add_executable(np_clipboard_console_worker tests/clipboard_console_worker.cpp)
    target_compile_definitions(np_clipboard_console_worker PRIVATE _WIN32_WINNT=0x0A00)
    np_apply_checks(np_clipboard_console_worker)
    np_embed_manifest(np_clipboard_console_worker)
    set(_np_clipboard_script tests/clipboard_windows_integration.py)
    set(_np_clipboard_args --exe "$<TARGET_FILE:np_exe>" --worker "$<TARGET_FILE:np_clipboard_console_worker>")

    add_executable(np_build_tests tests/build_contract_tests.cpp)
    target_link_libraries(np_build_tests PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(np_build_tests)
    np_embed_manifest(np_build_tests)
    add_test(NAME build_contract COMMAND np_build_tests)

    add_executable(np_path_tests tests/path_conversion_tests.cpp
      path_contracts.h path_conversion.h path_conversion.cpp)
    target_include_directories(np_path_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_path_tests PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(np_path_tests)
    np_embed_manifest(np_path_tests)
    add_test(NAME path_conversion COMMAND np_path_tests)

    add_executable(np_stream_tests tests/standard_streams_main.cpp tests/standard_streams_tests.cpp
      standard_streams.h standard_streams.cpp stream_failure.h
      stream_platform.h stream_platform_windows.cpp utf8.h utf8.cpp)
    target_include_directories(np_stream_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_stream_tests PRIVATE Catch2::Catch2)
    np_apply_checks(np_stream_tests)
    np_embed_manifest(np_stream_tests)
    add_test(NAME standard_streams COMMAND np_stream_tests)

    add_executable(np_stream_console_driver tests/standard_streams_console_driver.cpp
      standard_streams.h standard_streams.cpp stream_failure.h
      stream_platform.h stream_platform_windows.cpp utf8.h utf8.cpp)
    target_include_directories(np_stream_console_driver PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    np_apply_checks(np_stream_console_driver)
    np_embed_manifest(np_stream_console_driver)

    add_executable(np_shell_tests tests/shell_detection_tests.cpp
      shell_detection.h shell_detection.cpp)
    target_include_directories(np_shell_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_shell_tests PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(np_shell_tests)
    np_embed_manifest(np_shell_tests)
    add_test(NAME shell_detection COMMAND np_shell_tests)

    add_executable(np_shell_detection_driver tests/shell_detection_driver.cpp
      shell_detection.h shell_detection.cpp)
    target_include_directories(np_shell_detection_driver PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    np_apply_checks(np_shell_detection_driver)
    np_embed_manifest(np_shell_detection_driver)

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME cli COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_tests.py"
      --product "$<TARGET_FILE:np_exe>"
      --version-string "${PROJECT_VERSION}"
      --address-sanitizer "$<IF:${NP_ASAN_CONDITION},on,off>")
    set_tests_properties(cli PROPERTIES TIMEOUT 60)
    add_test(NAME cli_shells COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/shell_integration.py"
      --product "$<TARGET_FILE:np_exe>"
      --driver "$<TARGET_FILE:np_shell_detection_driver>")
    set_tests_properties(cli_shells PROPERTIES TIMEOUT 120)
    add_test(NAME standard_streams_console COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/console_integration.py"
      --driver "$<TARGET_FILE:np_stream_console_driver>")
    set_tests_properties(standard_streams_console PROPERTIES TIMEOUT 30)
    add_test(NAME cli_console COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/console_integration.py"
      --driver "$<TARGET_FILE:np_stream_console_driver>"
      --product "$<TARGET_FILE:np_exe>")
    set_tests_properties(cli_console PROPERTIES TIMEOUT 30)
  else()
    add_executable(np_clipboard_macos_adapter_tests tests/clipboard_macos_adapter_tests.mm
      clipboard.h ${_np_clipboard_sources})
    target_include_directories(np_clipboard_macos_adapter_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_clipboard_macos_adapter_tests PRIVATE Catch2::Catch2WithMain "${_np_clipboard_library}")
    np_apply_checks(np_clipboard_macos_adapter_tests)
    add_test(NAME clipboard_macos_adapter COMMAND np_clipboard_macos_adapter_tests)

    add_executable(np_clipboard_macos_readback tests/clipboard_macos_readback.mm)
    target_link_libraries(np_clipboard_macos_readback PRIVATE "${_np_clipboard_library}")
    np_apply_checks(np_clipboard_macos_readback)
    set(_np_clipboard_script tests/macos_clipboard_integration.py)
    set(_np_clipboard_args "$<TARGET_FILE:np_exe>" "$<TARGET_FILE:np_clipboard_macos_readback>")

    add_executable(np_url_codec_tests tests/url_codec_tests.cpp
      url_codec.h url_codec.cpp)
    target_include_directories(np_url_codec_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_url_codec_tests PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(np_url_codec_tests)
    add_test(NAME url_codec COMMAND np_url_codec_tests)

    add_executable(np_shell_literal_tests tests/shell_literal_tests.cpp
      shell_literal.h shell_literal.cpp)
    target_include_directories(np_shell_literal_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_shell_literal_tests PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(np_shell_literal_tests)
    add_test(NAME shell_literal COMMAND np_shell_literal_tests)

    add_executable(np_mac_path_tests tests/mac_path_conversion_tests.cpp
      mac_path_conversion.h mac_path_conversion.cpp url_codec.h url_codec.cpp
      path_output.h path_output_macos.cpp shell_literal.h shell_literal.cpp
      utf8.h utf8.cpp)
    target_include_directories(np_mac_path_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_mac_path_tests PRIVATE Catch2::Catch2WithMain)
    np_apply_checks(np_mac_path_tests)
    add_test(NAME mac_path_conversion COMMAND np_mac_path_tests)

    add_executable(np_stream_tests tests/standard_streams_main.cpp
      tests/standard_streams_tests.cpp standard_streams.h standard_streams.cpp
      stream_failure.h stream_platform.h stream_platform_macos.cpp utf8.h utf8.cpp)
    target_include_directories(np_stream_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(np_stream_tests PRIVATE Catch2::Catch2)
    np_apply_checks(np_stream_tests)
    add_test(NAME standard_streams COMMAND np_stream_tests)

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME cli COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/macos_cli_tests.py"
      --product "$<TARGET_FILE:np_exe>" --version "${PROJECT_VERSION}")

    add_executable(np_startup_failure_driver main.cpp application.h
      stream_platform.h stream_failure.h tests/startup_failure_driver.cpp)
    target_include_directories(np_startup_failure_driver PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    np_apply_checks(np_startup_failure_driver)

    add_executable(np_unexpected_failure_driver main.cpp application.h application.cpp
      path_output.h path_output_macos.cpp path_contracts.h mac_path_conversion.h
      shell_literal.h shell_literal.cpp tests/unexpected_failure_driver.cpp
      standard_streams.h standard_streams.cpp stream_failure.h stream_platform.h
      stream_platform_macos.cpp utf8.h utf8.cpp)
    target_include_directories(np_unexpected_failure_driver PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
    add_dependencies(np_unexpected_failure_driver np_project_identity)
    np_apply_checks(np_unexpected_failure_driver)
    foreach(driver IN ITEMS np_startup_failure_driver np_unexpected_failure_driver)
      get_target_property(_driver_sources "${driver}" SOURCES)
      source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${_driver_sources})
    endforeach()

    add_test(NAME cli_shells COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/macos_shell_integration.py"
      --product "$<TARGET_FILE:np_exe>")
    add_test(NAME cli_streams COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/macos_stream_integration.py"
      --product "$<TARGET_FILE:np_exe>"
      --startup-driver "$<TARGET_FILE:np_startup_failure_driver>"
      --unexpected-driver "$<TARGET_FILE:np_unexpected_failure_driver>")
    set_tests_properties(cli cli_shells cli_streams PROPERTIES TIMEOUT 60)
  endif()
  if(WIN32)
    find_program(NP_MT_EXECUTABLE NAMES mt.exe
      HINTS
        "$ENV{CMAKE_WINDOWS_KITS_10_DIR}"
        "[HKEY_LOCAL_MACHINE/SOFTWARE/Microsoft/Windows Kits/Installed Roots;KitsRoot10]"
      PATH_SUFFIXES
        "bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/${CMAKE_VS_PLATFORM_TOOLSET_HOST_ARCHITECTURE}"
      REQUIRED)
    add_test(NAME executable_manifests COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_contract.py" manifests
      --mt "${NP_MT_EXECUTABLE}" --product "$<TARGET_FILE:np_exe>"
      --test "$<TARGET_FILE:np_build_tests>" --test "$<TARGET_FILE:np_path_tests>"
      --test "$<TARGET_FILE:np_stream_tests>"
      --test "$<TARGET_FILE:np_stream_console_driver>"
      --test "$<TARGET_FILE:np_shell_tests>"
      --test "$<TARGET_FILE:np_shell_detection_driver>"
      --test "$<TARGET_FILE:np_clipboard_tests>" --test "$<TARGET_FILE:np_clipboard_unexpected_tests>"
      --test "$<TARGET_FILE:np_clipboard_windows_tests>" --test "$<TARGET_FILE:np_clipboard_console_worker>")
  endif()
  add_test(NAME clipboard_real COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/${_np_clipboard_script}" ${_np_clipboard_args})
  set_tests_properties(clipboard_real PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)

  add_test(NAME git_identity_refresh COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/build_contract.py" identity
    --source "${CMAKE_CURRENT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}"
    --git "${GIT_EXECUTABLE}" --generator "${CMAKE_GENERATOR}"
    --system-name "${CMAKE_SYSTEM_NAME}"
    "--toolset=${CMAKE_GENERATOR_TOOLSET}"
    --compiler "${CMAKE_CXX_COMPILER}" --config "$<CONFIG>"
    --ninja "${CMAKE_MAKE_PROGRAM}"
    --sdk "${CMAKE_OSX_SYSROOT}" --architecture "${CMAKE_OSX_ARCHITECTURES}"
    --deployment "${CMAKE_OSX_DEPLOYMENT_TARGET}"
    --project-version "${PROJECT_VERSION}"
    --work "${CMAKE_CURRENT_BINARY_DIR}/identity-fixture-$<CONFIG>")
  set_tests_properties(git_identity_refresh PROPERTIES TIMEOUT 180)
  if(WIN32)
    set(_np_terminal_cli_test cli_console)
  else()
    set(_np_terminal_cli_test cli_streams)
  endif()
  set_tests_properties(cli cli_shells git_identity_refresh ${_np_terminal_cli_test}
    PROPERTIES ENVIRONMENT "NP_COPY_TO_CLIPBOARD=0")
  if(WIN32 AND NP_ENABLE_COVERAGE)
    add_custom_target(coverage
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CollectCoverage.py"
        --ctest "${CMAKE_CTEST_COMMAND}" --build "${CMAKE_CURRENT_BINARY_DIR}"
        --profdata "${NP_LLVM_PROFDATA}" --cov "${NP_LLVM_COV}"
        --output "${NP_COVERAGE_DIRECTORY}"
        --object "$<TARGET_FILE:np_exe>" --object "$<TARGET_FILE:np_build_tests>"
        --object "$<TARGET_FILE:np_path_tests>"
        --object "$<TARGET_FILE:np_stream_tests>"
        --object "$<TARGET_FILE:np_stream_console_driver>"
        --object "$<TARGET_FILE:np_shell_tests>"
        --object "$<TARGET_FILE:np_shell_detection_driver>"
        --object "$<TARGET_FILE:np_clipboard_tests>" --object "$<TARGET_FILE:np_clipboard_unexpected_tests>"
        --object "$<TARGET_FILE:np_clipboard_windows_tests>" --object "$<TARGET_FILE:np_clipboard_console_worker>"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/clipboard_windows.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/application.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/path_output_windows.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/path_conversion.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/shell_detection.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/standard_streams.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/utf8.cpp"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/stream_platform_windows.cpp"
      DEPENDS np_exe np_build_tests np_path_tests np_stream_tests
        np_stream_console_driver np_shell_tests np_shell_detection_driver
        np_clipboard_tests np_clipboard_unexpected_tests np_clipboard_windows_tests
        np_clipboard_console_worker VERBATIM)
    set_property(TARGET coverage PROPERTY FOLDER support/tools)
  endif()
  unset(CMAKE_FOLDER)
endif()

add_custom_target(format-check
  COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunClangFormat.cmake"
  VERBATIM)
set_property(TARGET format-check PROPERTY FOLDER support/tools)

message(STATUS "np: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}; C++23")
set(CMAKE_FOLDER support/generated)

install(TARGETS np_exe RUNTIME DESTINATION . COMPONENT Runtime)
install(FILES "${PROJECT_SOURCE_DIR}/../README.md" "${PROJECT_SOURCE_DIR}/../LICENSE"
  DESTINATION . COMPONENT Runtime)

set(CPACK_GENERATOR ZIP)
if(WIN32)
  set(CPACK_PACKAGE_FILE_NAME "np-v${PROJECT_VERSION}-windows-x64")
else()
  set(CPACK_PACKAGE_FILE_NAME "np-v${PROJECT_VERSION}-macos-${CMAKE_OSX_ARCHITECTURES}")
endif()
set(CPACK_PACKAGE_DIRECTORY "${PROJECT_BINARY_DIR}/packages")
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
# Package only the product and its documentation, including when tests are built.
set(CPACK_INSTALL_CMAKE_PROJECTS "${PROJECT_BINARY_DIR};${PROJECT_NAME};Runtime;/")
include(CPack)
