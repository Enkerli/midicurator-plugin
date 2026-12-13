#pragma once
#include "PluginProcessor.h"
#include "../enkerli-juce/src/EnkerliWebView.h"
#include "../enkerli-juce/src/FileExport.h"
#include "../enkerli-juce/src/FileImport.h"
#include "BinaryDataWebUI.h"
#include "SuiteLibrary.h"

class MIDIcuratorEditor : public juce::AudioProcessorEditor,
                          private juce::Timer
{
public:
    explicit MIDIcuratorEditor (MIDIcuratorProcessor& p)
        : juce::AudioProcessorEditor (p),
          proc (p),
          web (
              { { "/index.html", { BinaryData::index_html, BinaryData::index_htmlSize, "text/html; charset=utf-8" } } },
              {
                  { "uiReady", [this] (const juce::var&) { pageReady = true; sendSavedState(); } },
                  { "enkerliSetClip", [this] (const juce::var& v) { proc.setClipFromPage (v); } },
                  { "enkerliClearClip", [this] (const juce::var&) { proc.clearClipFromPage(); } },
                  { "enkerliState", [this] (const juce::var& v) { proc.storeUiState (juce::JSON::toString (v)); } },
                  // Library: file-backed (IndexedDB is unreliable under juce://)
                  { "enkerliLoadLibrary", [this] (const juce::var&) { sendLibrary(); } },
                  { "enkerliStoreLibrary", [this] (const juce::var& v)
                      { MIDIcuratorProcessor::storeLibrary (v.getProperty ("json", "").toString()); } },
                  // WKWebView can't download/upload (TESTING.md) — native paths
                  { "enkerliSaveFile", [this] (const juce::var& v) { saveFile (v); } },
                  { "enkerliOpenFile", [this] (const juce::var& v) { openFile (v); } },
                  // The suite's shared library folder: read it, add new items (SuiteLibrary.h)
                  { "suiteLibraryList", [this] (const juce::var&)
                      { web.emit ("suiteLibrary", enkerli::suitelib::listing()); } },
                  { "suiteLibraryLoad", [this] (const juce::var& v)
                      { web.emit ("suiteLibraryItem", enkerli::suitelib::item (v.getProperty ("file", "").toString())); } },
                  { "enkerliLibrarySave", [this] (const juce::var& v)
                      { web.emit ("enkerliLibrarySaved", enkerli::suitelib::save (v.getProperty ("file", "").toString(),
                                                                               v.getProperty ("text", "").toString())); } },
              })
    {
        addAndMakeVisible (web);
        web.start();
        setSize (1100, 760);
        setResizable (true, true);
        startTimerHz (10);
    }

    void resized() override { web.setBounds (getLocalBounds()); }

private:
    void sendSavedState()
    {
        const auto json = proc.loadUiState();
        if (json.isEmpty())
            return;
        const auto state = juce::JSON::parse (json);
        if (! state.isVoid())
            web.emit ("state", state);
    }

    void sendLibrary()
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("json", MIDIcuratorProcessor::loadLibrary());
        web.emit ("library", juce::var (obj));
    }

    void saveFile (const juce::var& v)
    {
        const auto name = v.getProperty ("name", "export.bin").toString()
                              .replaceCharacters ("/\\:", "---");
        juce::MemoryOutputStream decoded;
        if (! juce::Base64::convertFromBase64 (decoded, v.getProperty ("b64", "").toString()))
            return;
        enkerli::exportBytes (*this, name, decoded.getMemoryBlock());
    }

    void openFile (const juce::var& v)
    {
        const auto patterns = v.getProperty ("patterns", "*").toString();
        juce::Component::SafePointer<MIDIcuratorEditor> safe (this);
        enkerli::importFile (*this, patterns,
            [safe] (const juce::String& name, const juce::MemoryBlock& bytes)
            {
                if (safe == nullptr)
                    return;
                auto* obj = new juce::DynamicObject();
                obj->setProperty ("name", name);
                obj->setProperty ("b64", juce::Base64::toBase64 (bytes.getData(), bytes.getSize()));
                safe->web.emit ("fileOpened", juce::var (obj));
            });
    }

    // (The clip conversion moved to the processor, which now keeps the clip as session state.)

    void timerCallback() override
    {
        if (! pageReady)
            return;
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("bpm", proc.transport.getBpm());
        obj->setProperty ("playing", proc.transport.isPlaying());
        obj->setProperty ("beat", proc.scheduler.getClipBeat());
        web.emit ("transport", juce::var (obj));
        // No `runtime` push. RuntimeInfo::snapshot was emitted here every ~2s
        // and nothing subscribed to it — this UI has no diagnostics display to
        // put it in, so it was work done on a timer for nobody (found by
        // music-suite tools/bridge-audit.mjs, 2026-07-30). Progression Studio
        // uses the same template and DOES subscribe; the C++ half was copied
        // here without the UI half. RuntimeInfo itself is untouched and still
        // available if a diagnostics panel ever wants it.
    }

    MIDIcuratorProcessor& proc;
    enkerli::BridgedWebView web;
    bool pageReady = false;
};

inline juce::AudioProcessorEditor* MIDIcuratorProcessor::createEditor()
{
    return new MIDIcuratorEditor (*this);
}
