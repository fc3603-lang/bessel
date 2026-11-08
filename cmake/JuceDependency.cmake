# Desktop builds consume an explicitly supplied, locked source tree. No downloads.
if(NOT APPLE)
    message(FATAL_ERROR "The first BESSEL desktop adapter targets macOS only")
endif()
if(NOT BESSEL_JUCE_SOURCE_DIR)
    message(FATAL_ERROR "Set BESSEL_JUCE_SOURCE_DIR to the exact source in third_party/juce.lock.json")
endif()
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/dependencies/verify-juce.py"
        "${BESSEL_JUCE_SOURCE_DIR}"
    RESULT_VARIABLE _bessel_juce_check
    OUTPUT_VARIABLE _bessel_juce_identity
    ERROR_VARIABLE _bessel_juce_error
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _bessel_juce_check EQUAL 0)
    message(FATAL_ERROR "${_bessel_juce_error}")
endif()
message(STATUS "BESSEL locked dependency: ${_bessel_juce_identity}")
set(JUCE_COPY_PLUGIN_AFTER_BUILD OFF CACHE BOOL "Keep all plugins isolated" FORCE)
add_subdirectory("${BESSEL_JUCE_SOURCE_DIR}" "${PROJECT_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
