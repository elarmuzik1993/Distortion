#pragma once
#include <JuceHeader.h>

namespace diag
{
    // Mirrors the parent of PluginEditor::getPresetDirectory() (same app-data product folder).
    inline juce::File productDir()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Monolit Beatz")
                   .getChildFile ("Sledge Distortion");
    }

    inline juce::File reportsDir()
    {
        auto d = productDir().getChildFile ("reports");
        if (! d.exists())
        {
            auto result = d.createDirectory();   // JUCE createDirectory() also creates parent dirs
            jassert (result.wasOk());             // surface failure (e.g. permissions) in debug builds
            juce::ignoreUnused (result);          // result unused in release (jassert compiled out)
        }
        return d;
    }

    inline juce::File settingsFile()  { return productDir().getChildFile ("settings.xml"); }

    // The NAM profile library (ProfileLibrary), next to Presets. Not created here:
    // the first import creates it.
    inline juce::File profilesDir()   { return productDir().getChildFile ("Profiles"); }
    // Copies of profiles from linked folders that a session used, by fingerprint,
    // so the session still opens after the file is moved. Never browsed.
    inline juce::File profileCacheDir() { return productDir().getChildFile ("ProfileCache"); }
    inline juce::File installIdFile() { return productDir().getChildFile ("installId"); }

    // Holds the UTC date ("YYYY-MM-DD") of the last successfully-sent launch ping, so
    // PingSender can cap sends to once per install per day.
    inline juce::File lastPingFile()  { return productDir().getChildFile ("lastPing"); }
}
