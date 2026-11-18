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
    AU_SANDBOX_SAFE TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    VST3_CATEGORIES Fx Tools)
include("${PROJECT_SOURCE_DIR}/cmake/BesselAuCompatibility.cmake")
# JUCE's macOS modules are Objective-C++. Hide their implementation symbols as
# well as C++ symbols, so a JUCE host cannot interpose its own String/runtime.
set_target_properties(bessel_plugin bessel_plugin_AU bessel_plugin_VST3
    PROPERTIES OBJCXX_VISIBILITY_PRESET hidden)
target_sources(bessel_plugin PRIVATE BesselProcessor.cpp HostParameter.cpp BesselEditor.cpp PresetSaveForm.cpp AssetLibrary.cpp)
target_include_directories(bessel_plugin PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(bessel_plugin PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(bessel_plugin PRIVATE
    bessel_core bessel_desktop_contract bessel_host_state juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(bessel_core bessel_desktop_contract bessel_host_state bessel_device_session
    PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(bessel_standalone_support STATIC StandaloneBridge.cpp JuceDeviceBackend.cpp)
target_include_directories(bessel_standalone_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(bessel_standalone_support PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(bessel_standalone_support PRIVATE bessel_plugin PUBLIC bessel_device_session
    juce::juce_audio_processors juce::juce_audio_devices)

juce_add_gui_app(bessel_standalone
    PRODUCT_NAME "BESSEL Development"
    COMPANY_NAME "HANKEL DSP"
    BUNDLE_ID "com.hankeldsp.bessel.development.standalone"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "BESSEL uses the audio input device you explicitly enable.")
target_sources(bessel_standalone PRIVATE StandaloneMain.cpp)
target_link_libraries(bessel_standalone PRIVATE bessel_standalone_support
    juce::juce_recommended_config_flags)

# Build products in a FileProvider folder may acquire Finder metadata that
# prevents resource signing. Test a content-only, locally signed native copy.
string(SHA256 _stage_key "${CMAKE_BINARY_DIR}")
string(SUBSTRING "${_stage_key}" 0 12 _stage_key)
set(_stage_root "$ENV{TMPDIR}")
if(NOT _stage_root)
    set(_stage_root "/private/tmp")
endif()
set(BESSEL_DESKTOP_STAGE_DIR "${_stage_root}/bessel-desktop-${_stage_key}"
    CACHE PATH "Owned local directory for signed development bundles")
add_custom_target(bessel_desktop_stage ALL
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/validation/stage-desktop.py"
        --build-dir "${CMAKE_BINARY_DIR}" --configuration "$<CONFIG>"
        --destination "${BESSEL_DESKTOP_STAGE_DIR}"
    DEPENDS bessel_plugin_AU bessel_plugin_VST3 bessel_standalone
    VERBATIM)

if(BUILD_TESTING)
    add_executable(bessel_editor_tests
        "${PROJECT_SOURCE_DIR}/tests/test_main.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_assets_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_presets_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_routing_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_effects_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_snapshot_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/preset_save_form_test.cpp")
    target_include_directories(bessel_editor_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests")
    target_link_libraries(bessel_editor_tests PRIVATE bessel_standalone_support)
    target_compile_definitions(bessel_editor_tests PRIVATE
        BESSEL_ENABLE_NAM=$<BOOL:${BESSEL_ENABLE_NAM}>
        BESSEL_TEST_EDITOR_USER_ASSETS=$<BOOL:${BESSEL_TEST_USER_ASSETS}>)
    if(BESSEL_TEST_USER_ASSETS)
        target_sources(bessel_editor_tests PRIVATE
            "${PROJECT_SOURCE_DIR}/tests/desktop/editor_user_reference_test.cpp"
            "${PROJECT_SOURCE_DIR}/tools/render/wav.cpp")
        target_include_directories(bessel_editor_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/render")
        target_compile_definitions(bessel_editor_tests PRIVATE
            BESSEL_USER_NAM_FIXTURE_PATH="${BESSEL_USER_NAM_FIXTURE}"
            BESSEL_USER_IR_FIXTURE_PATH="${BESSEL_USER_IR_FIXTURE}"
            BESSEL_EDITOR_NAM_REFERENCE="$<TARGET_FILE:bessel_nam_generic_reference>"
            BESSEL_EDITOR_CAB_REFERENCE="$<TARGET_FILE:bessel_cab_reference>")
        add_dependencies(bessel_editor_tests bessel_nam_generic_reference bessel_cab_reference)
    endif()
    add_test(NAME desktop_editor COMMAND bessel_editor_tests --group editor)
    set_tests_properties(desktop_editor PROPERTIES LABELS "desktop;editor" TIMEOUT 60)
    add_test(NAME desktop_editor_assets COMMAND bessel_editor_tests --group editor_assets)
    set_tests_properties(desktop_editor_assets PROPERTIES LABELS "desktop;editor;assets" TIMEOUT 180)
    add_test(NAME desktop_editor_presets COMMAND bessel_editor_tests --group editor_presets)
    set_tests_properties(desktop_editor_presets PROPERTIES LABELS "desktop;editor;presets" TIMEOUT 180)
    add_test(NAME desktop_editor_routing COMMAND bessel_editor_tests --group editor_routing)
    set_tests_properties(desktop_editor_routing PROPERTIES LABELS "desktop;editor;routing" TIMEOUT 180)
    add_test(NAME desktop_editor_effects COMMAND bessel_editor_tests --group editor_effects)
    set_tests_properties(desktop_editor_effects PROPERTIES LABELS "desktop;editor;effects" TIMEOUT 180)
    if(BESSEL_TEST_USER_ASSETS)
        add_test(NAME desktop_editor_routing_reference COMMAND bessel_editor_tests --group editor_routing_reference)
        set_tests_properties(desktop_editor_routing_reference PROPERTIES LABELS "desktop;editor;routing;assets" TIMEOUT 180)
    endif()
    add_test(NAME desktop_preset_save_form COMMAND bessel_editor_tests --group preset_save_form)
    set_tests_properties(desktop_preset_save_form PROPERTIES LABELS "desktop;editor;presets" TIMEOUT 60)
    add_executable(bessel_juce_processor_tests
        "${PROJECT_SOURCE_DIR}/tests/test_main.cpp"
        "${PROJECT_SOURCE_DIR}/tests/support/allocation_probe.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/juce_processor_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/legacy_state_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/standalone_test.cpp")
    target_include_directories(bessel_juce_processor_tests PRIVATE
        "${PROJECT_SOURCE_DIR}/tests" "${PROJECT_SOURCE_DIR}/adapters/juce")
    target_compile_definitions(bessel_juce_processor_tests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
        BESSEL_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    target_link_libraries(bessel_juce_processor_tests PRIVATE bessel_standalone_support)
    add_test(NAME desktop_processor COMMAND bessel_juce_processor_tests --group juce_processor)
    set_tests_properties(desktop_processor PROPERTIES LABELS "desktop;processor" TIMEOUT 180)
    add_test(NAME desktop_legacy_state COMMAND bessel_juce_processor_tests --group legacy_state)
    set_tests_properties(desktop_legacy_state PROPERTIES LABELS "desktop;processor;state" TIMEOUT 120)
    add_test(NAME desktop_standalone_bridge COMMAND bessel_juce_processor_tests --group standalone)
    set_tests_properties(desktop_standalone_bridge PROPERTIES LABELS "desktop;standalone" TIMEOUT 120)
    add_test(NAME desktop_standalone_closed COMMAND
        "${BESSEL_DESKTOP_STAGE_DIR}/BESSEL Development.app/Contents/MacOS/BESSEL Development"
        --verify-closed)
    set_tests_properties(desktop_standalone_closed PROPERTIES LABELS "desktop;standalone" TIMEOUT 30)
    add_executable(bessel_format_tests
        "${PROJECT_SOURCE_DIR}/tests/test_main.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/format_test.cpp")
    target_include_directories(bessel_format_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests")
    target_compile_definitions(bessel_format_tests PRIVATE JUCE_PLUGINHOST_VST3=1
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        BESSEL_TEST_VST3_PATH="$<TARGET_BUNDLE_DIR:bessel_plugin_VST3>")
    target_link_libraries(bessel_format_tests PRIVATE juce::juce_audio_processors_headless)
    add_dependencies(bessel_format_tests bessel_desktop_stage)
    add_test(NAME desktop_vst3_offline COMMAND bessel_format_tests --group format_vst3)
    set_tests_properties(desktop_vst3_offline PROPERTIES LABELS "desktop;vst3;format" TIMEOUT 120
        ENVIRONMENT "BESSEL_VST3_TEST_PATH=${BESSEL_DESKTOP_STAGE_DIR}/BESSEL Development.vst3")
    # Apple process-local AU registration is denied by some execution sandboxes.
    # Keep this explicit validator separate from the sandbox-compatible CTest
    # suite; a failed registration is an error, never a skipped/passing test.
    add_executable(bessel_au_format_probe "${PROJECT_SOURCE_DIR}/tests/desktop/au_format_probe.cpp")
    target_link_libraries(bessel_au_format_probe PRIVATE
        "-framework AudioToolbox" "-framework CoreFoundation")
    add_dependencies(bessel_au_format_probe bessel_desktop_stage)
    add_test(NAME desktop_dependency COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/desktop/test_dependency.py" "${BESSEL_JUCE_SOURCE_DIR}")
    set_tests_properties(desktop_dependency PROPERTIES LABELS "desktop;dependency" TIMEOUT 60)
endif()
