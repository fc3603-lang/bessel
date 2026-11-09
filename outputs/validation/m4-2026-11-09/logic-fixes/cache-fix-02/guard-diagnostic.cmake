file(READ "/Users/fc/Documents/bessel audio/bessel-main/build/dependencies/JUCE-d60b7a78030661574a615b586d9325ba7a7fa7dd/modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm" text)
string(REGEX MATCHALL "juceFilter->setNonRealtime \\(shouldBeOffline\\);" matches "${text}")
list(LENGTH matches count)
message("matched_text=${matches}; list_count=${count}")
