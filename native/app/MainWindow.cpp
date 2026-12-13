#include "MainWindow.h"

namespace phase
{
MainWindow::MainWindow (const juce::String& title, std::unique_ptr<juce::Component> content)
    : juce::DocumentWindow (title, juce::Colour (0xff0d0e10), juce::DocumentWindow::allButtons)
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (1000, 640, 10000, 10000);
    content->setSize (1500, 920); // same default as electron/main.cjs
    setContentOwned (content.release(), true);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void MainWindow::closeButtonPressed() { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
} // namespace phase
