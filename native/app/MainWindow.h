#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace phase
{
class MainWindow final : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& title, std::unique_ptr<juce::Component> content);
    void closeButtonPressed() override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};
} // namespace phase
