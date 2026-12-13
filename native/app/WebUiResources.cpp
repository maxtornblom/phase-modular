#include "WebUiResources.h"

#include <PhaseWebUIData.h>

namespace phase
{
std::unique_ptr<WebUiResources> WebUiResources::embedded()
{
    std::unique_ptr<WebUiResources> r (new WebUiResources());
    r->zip = std::make_unique<juce::ZipFile> (std::unique_ptr<juce::InputStream> (
        std::make_unique<juce::MemoryInputStream> (PhaseWebUIData::webui_zip, (size_t) PhaseWebUIData::webui_zipSize, false)));
    r->zipEntries = (size_t) r->zip->getNumEntries();
    r->stub = r->zip->getIndexOfFileName ("phase-stub.txt") >= 0;
    return r;
}

std::unique_ptr<WebUiResources> WebUiResources::fromDirectory (const juce::File& d)
{
    std::unique_ptr<WebUiResources> r (new WebUiResources());
    r->dir = d;
    return r;
}

void WebUiResources::addPage (const juce::String& path, const juce::String& html) { pages[path] = html; }

juce::String WebUiResources::describe() const
{
    if (zip != nullptr)
        return "embedded zip (" + juce::String ((int) zipEntries) + " entries" + (stub ? ", STUB page" : "") + ")";
    return "directory " + dir.getFullPathName();
}

juce::String WebUiResources::mimeTypeFor (const juce::String& name)
{
    static const std::map<juce::String, juce::String> mime {
        { "html", "text/html; charset=utf-8" }, { "htm", "text/html; charset=utf-8" },
        { "js", "text/javascript; charset=utf-8" }, { "mjs", "text/javascript; charset=utf-8" },
        { "css", "text/css; charset=utf-8" },       { "json", "application/json" },
        { "map", "application/json" },              { "svg", "image/svg+xml" },
        { "png", "image/png" },                     { "jpg", "image/jpeg" },
        { "jpeg", "image/jpeg" },                   { "gif", "image/gif" },
        { "webp", "image/webp" },                   { "ico", "image/x-icon" },
        { "wasm", "application/wasm" },             { "woff", "font/woff" },
        { "woff2", "font/woff2" },                  { "ttf", "font/ttf" },
        { "otf", "font/otf" },                      { "txt", "text/plain; charset=utf-8" },
        { "wav", "audio/wav" },                     { "mp3", "audio/mpeg" },
    };
    const auto ext = name.fromLastOccurrenceOf (".", false, false).toLowerCase();
    if (auto it = mime.find (ext); it != mime.end())
        return it->second;
    return "application/octet-stream";
}

WebUiResources::Resource WebUiResources::makeResource (const void* data, size_t size, const juce::String& mime)
{
    Resource r;
    r.data.resize (size);
    if (size > 0)
        std::memcpy (r.data.data(), data, size);
    r.mimeType = mime;
    return r;
}

std::optional<WebUiResources::Resource> WebUiResources::serve (const juce::String& rawPath) const
{
    auto path = rawPath.upToFirstOccurrenceOf ("?", false, false).upToFirstOccurrenceOf ("#", false, false);
    path = juce::URL::removeEscapeChars (path);
    if (! path.startsWith ("/"))
        path = "/" + path;

    if (auto it = pages.find (path); it != pages.end())
    {
        const auto utf8 = it->second.toStdString();
        return makeResource (utf8.data(), utf8.size(), "text/html; charset=utf-8");
    }

    auto rel = path.substring (1);
    if (rel.isEmpty() || rel.endsWith ("/"))
        rel += "index.html";
    if (rel.contains ("..") || rel.contains ("\\"))
        return std::nullopt;

    const auto mime = mimeTypeFor (rel);

    if (zip != nullptr)
    {
        const int index = zip->getIndexOfFileName (rel);
        if (index < 0)
            return std::nullopt;
        std::unique_ptr<juce::InputStream> in (zip->createStreamForEntry (index));
        if (in == nullptr)
            return std::nullopt;
        juce::MemoryBlock mb;
        in->readIntoMemoryBlock (mb);
        return makeResource (mb.getData(), mb.getSize(), mime);
    }

    const auto f = dir.getChildFile (rel);
    if (! f.existsAsFile() || ! f.isAChildOf (dir))
        return std::nullopt;
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb))
        return std::nullopt;
    return makeResource (mb.getData(), mb.getSize(), mime);
}
} // namespace phase
