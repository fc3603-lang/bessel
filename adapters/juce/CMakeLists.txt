include("${PROJECT_SOURCE_DIR}/cmake/JuceDependency.cmake")

juce_add_plugin(bessel_plugin
    COMPANY_NAME "HANKEL DSP"
    BUNDLE_ID "com.hankeldsp.bessel.development"
    PLUGIN_MANUFACTURER_CODE Hnkl
    PLUGIN_CODE Bssl
    FORMATS AU VST3
    PRODUCT_NAME "BESSEL Development"
    DESCRIPTION "BESSEL development adapter"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    VST3_CATEGORIES Fx Tools)
target_sources(bessel_plugin PRIVATE BesselProcessor.cpp HostParameter.cpp)
target_include_directories(bessel_plugin PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(bessel_plugin PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(bessel_plugin PRIVATE
    bessel_core bessel_desktop_contract bessel_host_state juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(bessel_core bessel_desktop_contract bessel_host_state
    PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(BUILD_TESTING)
    add_executable(bessel_juce_processor_tests
        "${PROJECT_SOURCE_DIR}/tests/test_main.cpp"
        "${PROJECT_SOURCE_DIR}/tests/support/allocation_probe.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/juce_processor_test.cpp")
    target_include_directories(bessel_juce_processor_tests PRIVATE
        "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/adapters/juce")
    target_compile_definitions(bessel_juce_processor_tests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(bessel_juce_processor_tests PRIVATE
        bessel_plugin bessel_desktop_contract bessel_host_state bessel_core
        juce::juce_audio_processors)
    add_test(NAME desktop_processor COMMAND bessel_juce_processor_tests --group juce_processor)
    set_tests_properties(desktop_processor PROPERTIES LABELS "desktop;processor" TIMEOUT 180)
    add_test(NAME desktop_dependency COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/desktop/test_dependency.py" "${BESSEL_JUCE_SOURCE_DIR}")
    set_tests_properties(desktop_dependency PROPERTIES LABELS "desktop;dependency" TIMEOUT 60)
endif()
