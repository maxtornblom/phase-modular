// Built-in bridge test pages (served at /__phase/...) and the same scripts for injection into the real UI.
#pragma once

#include <juce_core/juce_core.h>

namespace phase::testpages
{
/** Self-contained JS: runs the bridge selftest and reports via host.selftestResult.
    uiChecks=true additionally checks that the React app mounted (#root has children). */
juce::String selftestScript (bool uiChecks);

/** Self-contained JS: measures frame throughput for `seconds` and reports via host.selftestResult. */
juce::String benchScript (double seconds);

/** HTML wrapper page around a script (served by the resource provider). */
juce::String pageFor (const juce::String& title, const juce::String& script);
} // namespace phase::testpages
