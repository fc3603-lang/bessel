# Optional, explicit source-only dependency. Configuration never downloads.
if(NOT BESSEL_NAM_SOURCE_DIR OR NOT BESSEL_EIGEN_SOURCE_DIR)
    message(FATAL_ERROR "NAM requires explicit locked BESSEL_NAM_SOURCE_DIR and BESSEL_EIGEN_SOURCE_DIR")
endif()
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/dependencies/verify-nam.py"
    --nam "${BESSEL_NAM_SOURCE_DIR}" --eigen "${BESSEL_EIGEN_SOURCE_DIR}"
    RESULT_VARIABLE _nam_check OUTPUT_VARIABLE _nam_identity ERROR_VARIABLE _nam_error)
if(NOT _nam_check EQUAL 0)
    message(FATAL_ERROR "${_nam_error}")
endif()
message(STATUS "BESSEL locked dependency: ${_nam_identity}")
set(_nam_compat "${CMAKE_BINARY_DIR}/nam-lstm-compat")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/dependencies/patch-nam-lstm.py"
    "${BESSEL_NAM_SOURCE_DIR}" "${_nam_compat}"
    RESULT_VARIABLE _nam_patch ERROR_VARIABLE _nam_patch_error)
if(NOT _nam_patch EQUAL 0)
    message(FATAL_ERROR "${_nam_patch_error}")
endif()
add_library(bessel_nam STATIC "${_nam_compat}/NAM/lstm.cpp"
    "${BESSEL_NAM_SOURCE_DIR}/NAM/dsp.cpp" "${BESSEL_NAM_SOURCE_DIR}/NAM/activations.cpp")
file(GLOB _nam_full_sources "${BESSEL_NAM_SOURCE_DIR}/NAM/*.cpp" "${BESSEL_NAM_SOURCE_DIR}/NAM/wavenet/*.cpp")
set(_nam_extra_sources ${_nam_full_sources})
list(FILTER _nam_extra_sources EXCLUDE REGEX "/(lstm|dsp|activations)\\.cpp$")
target_sources(bessel_nam PRIVATE ${_nam_extra_sources})
target_include_directories(bessel_nam PUBLIC "${_nam_compat}/NAM")
target_include_directories(bessel_nam SYSTEM PUBLIC "${BESSEL_NAM_SOURCE_DIR}/NAM"
    "${BESSEL_NAM_SOURCE_DIR}/Dependencies/nlohmann" "${BESSEL_EIGEN_SOURCE_DIR}")
target_compile_definitions(bessel_nam PUBLIC NAM_SAMPLE_FLOAT EIGEN_RUNTIME_NO_MALLOC)
set_target_properties(bessel_nam PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
target_sources(bessel_core PRIVATE src/modules/amp/nam_amp.cpp src/modules/amp/nam_wavenet.cpp)
target_link_libraries(bessel_core PRIVATE bessel_nam)

if(BUILD_TESTING)
    target_link_libraries(bessel_core_tests PRIVATE bessel_nam)
    target_compile_definitions(bessel_core_tests PRIVATE
        BESSEL_USER_ASSETS_ENABLED=$<BOOL:${BESSEL_TEST_USER_ASSETS}>)
    # A different process links pristine upstream LSTM, never the patched class.
    add_library(bessel_nam_pristine STATIC "${BESSEL_NAM_SOURCE_DIR}/NAM/lstm.cpp"
        "${BESSEL_NAM_SOURCE_DIR}/NAM/dsp.cpp" "${BESSEL_NAM_SOURCE_DIR}/NAM/activations.cpp")
    target_include_directories(bessel_nam_pristine SYSTEM PUBLIC "${BESSEL_NAM_SOURCE_DIR}/NAM"
        "${BESSEL_NAM_SOURCE_DIR}/Dependencies/nlohmann" "${BESSEL_EIGEN_SOURCE_DIR}")
    target_compile_definitions(bessel_nam_pristine PUBLIC NAM_SAMPLE_FLOAT EIGEN_RUNTIME_NO_MALLOC)
    add_executable(bessel_nam_reference "${PROJECT_SOURCE_DIR}/tests/support/nam_reference.cpp"
        "${PROJECT_SOURCE_DIR}/tools/render/wav.cpp")
    target_include_directories(bessel_nam_reference PRIVATE "${PROJECT_SOURCE_DIR}/tools/render")
    target_link_libraries(bessel_nam_reference PRIVATE bessel_nam_pristine)
    target_compile_definitions(bessel_core_tests PRIVATE
        BESSEL_NAM_REFERENCE_PATH="$<TARGET_FILE:bessel_nam_reference>"
        BESSEL_NAM_FIXTURE_PATH="${BESSEL_NAM_SOURCE_DIR}/example_models/lstm.nam")
    add_dependencies(bessel_core_tests bessel_nam_reference)
    add_test(NAME core_nam_amp COMMAND bessel_core_tests --group nam_amp)
    set_tests_properties(core_nam_amp PROPERTIES LABELS "nam_amp;assets" TIMEOUT 180)

    # Full unmodified registration set includes SlimmableContainer's default full-size selection.
    add_library(bessel_nam_full_pristine OBJECT ${_nam_full_sources})
    target_include_directories(bessel_nam_full_pristine SYSTEM PUBLIC "${BESSEL_NAM_SOURCE_DIR}/NAM"
        "${BESSEL_NAM_SOURCE_DIR}/Dependencies/nlohmann" "${BESSEL_EIGEN_SOURCE_DIR}")
    target_compile_definitions(bessel_nam_full_pristine PUBLIC NAM_SAMPLE_FLOAT EIGEN_RUNTIME_NO_MALLOC)
    add_executable(bessel_nam_generic_reference "${PROJECT_SOURCE_DIR}/tests/support/nam_generic_reference.cpp"
        "${PROJECT_SOURCE_DIR}/tools/render/wav.cpp")
    target_include_directories(bessel_nam_generic_reference PRIVATE "${PROJECT_SOURCE_DIR}/tools/render")
    target_link_libraries(bessel_nam_generic_reference PRIVATE bessel_nam_full_pristine)
    target_compile_definitions(bessel_core_tests PRIVATE
        BESSEL_NAM_WAVENET_REFERENCE_PATH="$<TARGET_FILE:bessel_nam_generic_reference>")
    add_dependencies(bessel_core_tests bessel_nam_generic_reference)
    add_executable(bessel_user_chain_probe "${PROJECT_SOURCE_DIR}/tests/support/user_chain_probe.cpp"
        "${PROJECT_SOURCE_DIR}/tools/render/wav.cpp"
        "${PROJECT_SOURCE_DIR}/tests/support/allocation_probe.cpp")
    target_include_directories(bessel_user_chain_probe PRIVATE "${PROJECT_SOURCE_DIR}/tests"
        "${PROJECT_SOURCE_DIR}/tools/render")
    target_link_libraries(bessel_user_chain_probe PRIVATE bessel_core)
    if(BESSEL_TEST_USER_ASSETS)
        if(NOT EXISTS "${BESSEL_USER_NAM_FIXTURE}" OR NOT EXISTS "${BESSEL_USER_IR_FIXTURE}")
            message(FATAL_ERROR "User-asset acceptance requires explicit existing BESSEL_USER_NAM_FIXTURE and BESSEL_USER_IR_FIXTURE")
        endif()
        target_compile_definitions(bessel_core_tests PRIVATE
            BESSEL_USER_NAM_FIXTURE_PATH="${BESSEL_USER_NAM_FIXTURE}")
        add_test(NAME core_nam_wavenet COMMAND bessel_core_tests --group nam_wavenet)
        set_tests_properties(core_nam_wavenet PROPERTIES LABELS "nam_wavenet;assets" TIMEOUT 300)
        add_test(NAME user_amp_cab_chain COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/integration/test_user_model_chain.py"
        "$<TARGET_FILE:bessel_model_render>" "$<TARGET_FILE:bessel_nam_generic_reference>"
        "$<TARGET_FILE:bessel_cab_reference>" "$<TARGET_FILE:bessel_user_chain_probe>"
        "${BESSEL_USER_NAM_FIXTURE}" "${BESSEL_USER_IR_FIXTURE}")
        set_tests_properties(user_amp_cab_chain PROPERTIES LABELS "assets;nam_wavenet;integration" TIMEOUT 300)
    else()
        message(STATUS "BESSEL user-asset acceptance is disabled; no user-model acceptance claim")
    endif()
endif()
