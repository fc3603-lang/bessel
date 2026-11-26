# Keep the locked JUCE source immutable. Compile a generated AU wrapper with a
# narrowly scoped cache invalidation and negotiated-layout synchronization.
set(_bessel_au_original
    "${BESSEL_JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm")
file(READ "${_bessel_au_original}" _bessel_au_text)
set(_bessel_au_needle "juceFilter->setNonRealtime (shouldBeOffline);")
string(REGEX MATCHALL "juceFilter->setNonRealtime \\(shouldBeOffline\\)"
    _bessel_au_matches "${_bessel_au_text}")
list(LENGTH _bessel_au_matches _bessel_au_count)
if(NOT _bessel_au_count EQUAL 1)
    message(FATAL_ERROR "Locked AU mode-change site changed; review cache compatibility patch")
endif()
string(REPLACE "${_bessel_au_needle}"
    "${_bessel_au_needle}\n                            ResetRenderTime(); // BESSEL: new render epoch, even at the same sample time."
    _bessel_au_text "${_bessel_au_text}")
# AU stream formats are negotiated before Initialize, while JUCE normally syncs
# its processor buses only in Initialize. An earlier ClassInfo restore must see
# those formats too, or a valid saved mono/aux Rig is rejected against defaults.
# Never renegotiate an initialized processor from a state-restore callback.
set(_bessel_au_restore_needle "CFDictionaryRef dict = (CFDictionaryRef) inData;")
string(REGEX MATCHALL "CFDictionaryRef dict = \\(CFDictionaryRef\\) inData"
    _bessel_au_restore_matches "${_bessel_au_text}")
list(LENGTH _bessel_au_restore_matches _bessel_au_restore_count)
if(NOT _bessel_au_restore_count EQUAL 1)
    message(FATAL_ERROR "Locked AU restore site changed; review layout compatibility patch")
endif()
string(REPLACE "${_bessel_au_restore_needle}"
    "if (! IsInitialized())\n            {\n                if (const auto err = syncProcessorWithAudioUnit())\n                    return err;\n            }\n\n            ${_bessel_au_restore_needle}"
    _bessel_au_text "${_bessel_au_text}")
set(_bessel_au_generated "${CMAKE_CURRENT_BINARY_DIR}/bessel_au_client.mm")
file(GENERATE OUTPUT "${_bessel_au_generated}" CONTENT "${_bessel_au_text}")
set_source_files_properties("${_bessel_au_original}" PROPERTIES HEADER_FILE_ONLY TRUE)
# Both AU targets (the aufx and the aumf trial) compile the same patched wrapper.
target_sources(bessel_plugin_AU PRIVATE "${_bessel_au_generated}")
target_sources(bessel_midi_au_AU PRIVATE "${_bessel_au_generated}")
