// Stub (day-0 contract): hosts nothing. Replaced by work package D.
#include "PluginHost.h"

namespace phase::hosting
{
struct PluginHost::Impl
{
};

PluginHost::PluginHost() : impl(std::make_unique<Impl>()) {}
PluginHost::~PluginHost() = default;
juce::Array<juce::PluginDescription> PluginHost::scan(const juce::StringArray&) { return {}; }
juce::Array<juce::PluginDescription> PluginHost::list() const { return {}; }
bool PluginHost::load(const juce::String&, juce::String& error)
{
    error = "plugin hosting not implemented yet";
    return false;
}
void PluginHost::unload() {}
void PluginHost::openEditor() {}
void PluginHost::closeEditor() {}
void PluginHost::prepare(double, int) {}
void PluginHost::process(juce::AudioBuffer<float>&, const HostNote*, int) noexcept {}
} // namespace phase::hosting
