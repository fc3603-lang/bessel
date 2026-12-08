include("${PROJECT_SOURCE_DIR}/cmake/JuceDependency.cmake")

# One JUCE plug-in target per MIDI setting: JUCE fixes MIDI input per target at
# compile time, and for an AU it also decides the type (MIDI in makes it aumf).
#   bessel_plugin   AU   aufx Bssl Hnkl, no MIDI: unchanged, for audio-track inserts.
#   bessel_vst      VST3 same codes (same VST3 class IDs), with MIDI input and output (Scene MIDI).
#   bessel_midi_au  AU   aumf Bsmc Hnkl, MIDI-controlled effect with MIDI output: a trial, staged only.
# MIDI output does not change an AU's type (only MIDI input makes it aumf).
set(_bessel_plugin_sources BesselProcessor.cpp HostParameter.cpp BesselEditor.cpp PresetSaveForm.cpp
    AssetLibrary.cpp GlobalSetup.cpp PerformanceSet.cpp LivePanel.cpp LibraryBackup.cpp GlobalPanel.cpp AnalyserView.cpp Appearance.cpp ModelBrowser.cpp CabStageView.cpp EqCurveView.cpp GlobalEqPanel.cpp AuditionBar.cpp InlineTuner.cpp PresetTags.cpp PresetBrowser.cpp)
function(bessel_add_plugin target formats code product bundle midi)
    juce_add_plugin(${target}
        COMPANY_NAME "HANKEL DSP"
        BUNDLE_ID "${bundle}"
        PLUGIN_MANUFACTURER_CODE Hnkl
        PLUGIN_CODE ${code}
        FORMATS ${formats}
        PRODUCT_NAME "${product}"
        DESCRIPTION "BESSEL development adapter"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT ${midi}
        NEEDS_MIDI_OUTPUT ${midi}
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        AU_SANDBOX_SAFE TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL FALSE
        VST3_CATEGORIES Fx Tools)
    # JUCE's macOS modules are Objective-C++. Hide their implementation symbols as
    # well as C++ symbols, so a JUCE host cannot interpose its own String/runtime.
    set_target_properties(${target} ${target}_${formats} PROPERTIES OBJCXX_VISIBILITY_PRESET hidden)
    target_sources(${target} PRIVATE ${_bessel_plugin_sources})
    target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target} PRIVATE
        bessel_core bessel_desktop_contract bessel_host_state juce::juce_audio_processors juce::juce_audio_formats
        PUBLIC juce::juce_recommended_config_flags)
endfunction()
bessel_add_plugin(bessel_plugin AU Bssl "BESSEL Development" "com.hankeldsp.bessel.development" FALSE)
bessel_add_plugin(bessel_vst VST3 Bssl "BESSEL Development" "com.hankeldsp.bessel.development" TRUE)
bessel_add_plugin(bessel_midi_au AU Bsmc "BESSEL Development MIDI"
    "com.hankeldsp.bessel.development.midi" TRUE)
include("${PROJECT_SOURCE_DIR}/cmake/BesselAuCompatibility.cmake")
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
    DEPENDS bessel_plugin_AU bessel_vst_VST3 bessel_midi_au_AU bessel_standalone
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
        "${PROJECT_SOURCE_DIR}/tests/desktop/editor_audition_test.cpp"
        "${PROJECT_SOURCE_DIR}/tests/desktop/preset_save_form_test.cpp")
    target_include_directories(bessel_editor_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests")
    target_link_libraries(bessel_editor_tests PRIVATE bessel_standalone_support)
    target_compile_definitions(bessel_editor_tests PRIVATE
        BESSEL_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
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
    add_test(NAME desktop_editor_audition COMMAND bessel_editor_tests --group editor_audition)
    set_tests_properties(desktop_editor_audition PROPERTIES LABELS "desktop;editor;audition" TIMEOUT 180)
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
        BESSEL_SOURCE_DIR="${PROJECT_SOURCE_DIR}" BESSEL_ENABLE_NAM=$<BOOL:${BESSEL_ENABLE_NAM}>)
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
        BESSEL_TEST_VST3_PATH="$<TARGET_BUNDLE_DIR:bessel_vst_VST3>")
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
    add_test(NAME desktop_plugin_identity COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/desktop/test_plugin_identity.py" "${BESSEL_DESKTOP_STAGE_DIR}")
    set_tests_properties(desktop_plugin_identity PROPERTIES LABELS "desktop;format" TIMEOUT 60)
    add_test(NAME desktop_dependency COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/desktop/test_dependency.py" "${BESSEL_JUCE_SOURCE_DIR}")
    set_tests_properties(desktop_dependency PROPERTIES LABELS "desktop;dependency" TIMEOUT 60)
endif()
