#pragma once
/*
 * The Enkerli suite library folder, for MIDIcurator's page.
 *
 * Every desktop plugin of the suite keeps its saves in one shared folder,
 * one envelope file per item in items/ (music-suite docs/LIBRARY_SPEC.md §3).
 * The folder is found the same way as music-suite's
 * plugins/learner-dpf/core/SuiteLibrary.hpp, which writes it:
 *
 *   macOS    ~/Library/Application Support/Enkerli/Library
 *   Linux    $XDG_DATA_HOME/enkerli/library, else ~/.local/share/enkerli/library
 *   Windows  %APPDATA%\Enkerli\Library
 *   ENKERLI_LIBRARY_DIR, when set, wins.
 *
 * MIDIcurator reads every item and adds its own: save() writes one new
 * file for an item the page made (app "midicurator"), and never replaces,
 * changes or removes a file that is there.
 * On iPad the AUv3 sandbox has its own (empty) folder until an App Group
 * shares one between the suite's apps.
 *
 * The page asks with suiteLibraryList and suiteLibraryLoad {file}; the
 * answers are suiteLibrary {dir, items} and suiteLibraryItem {file, text}
 * or {file, error}; enkerliLibrarySave {file, text} answers enkerliLibrarySaved
 * {file, ok, error?} (apps/MIDIcurator/src/lib/suite-library.ts).
 */
#include <juce_core/juce_core.h>

namespace enkerli::suitelib
{

inline juce::String env (const char* name)
{
    return juce::SystemStats::getEnvironmentVariable (name, {});
}

/** The library folder (it may not exist). An invalid File when no home is known. */
inline juce::File libraryDir()
{
    const auto over = env ("ENKERLI_LIBRARY_DIR");
    if (over.isNotEmpty() && juce::File::isAbsolutePath (over))
        return juce::File (over);
   #if JUCE_WINDOWS
    const auto appdata = env ("APPDATA");
    return appdata.isEmpty() ? juce::File() : juce::File (appdata).getChildFile ("Enkerli").getChildFile ("Library");
   #elif JUCE_MAC
    const auto home = env ("HOME");
    return home.isEmpty() ? juce::File()
                          : juce::File (home).getChildFile ("Library/Application Support/Enkerli/Library");
   #else
    const auto xdg = env ("XDG_DATA_HOME");
    if (xdg.isNotEmpty() && juce::File::isAbsolutePath (xdg))
        return juce::File (xdg).getChildFile ("enkerli").getChildFile ("library");
    const auto home = env ("HOME");
    return home.isEmpty() ? juce::File() : juce::File (home).getChildFile (".local/share/enkerli/library");
   #endif
}

inline juce::File itemsDir()
{
    const auto d = libraryDir();
    return d == juce::File() ? d : d.getChildFile ("items");
}

/** The same rule the writer uses: letters, digits, '.', '-', '_', ending in .json, no leading dot. */
inline bool safeFileName (const juce::String& name)
{
    if (name.length() < 6 || name.length() > 120 || name.startsWithChar ('.') || ! name.endsWith (".json"))
        return false;
    if (name.contains (".."))
        return false;
    return name.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_");
}

inline juce::String text (const juce::var& o, const char* key)
{
    const auto v = o.getProperty (key, {});
    return v.isString() ? v.toString() : juce::String();
}

/** {dir, items: [{file, id, kind, format, title, savedAt, app?, facets?}]}, newest first. */
inline juce::var listing()
{
    auto* out = new juce::DynamicObject();
    const auto dir = itemsDir();
    out->setProperty ("dir", dir == juce::File() ? juce::String() : libraryDir().getFullPathName());

    struct Row { juce::String savedAt; juce::var item; };
    std::vector<Row> rows;
    if (dir.isDirectory())
    {
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            const auto name = f.getFileName();
            if (! safeFileName (name))
                continue;
            const auto parsed = juce::JSON::parse (f.loadFileAsString());
            if (text (parsed, "envelope") != "enkerli-library-item")
                continue;
            auto* row = new juce::DynamicObject();
            row->setProperty ("file", name);
            for (auto* key : { "id", "kind", "format", "title", "savedAt" })
                row->setProperty (key, text (parsed, key));
            if (text (parsed, "title").isEmpty())
                row->setProperty ("title", f.getFileNameWithoutExtension());
            if (text (parsed, "app").isNotEmpty())
                row->setProperty ("app", text (parsed, "app"));
            const auto facets = parsed.getProperty ("facets", {});
            if (facets.isObject())
                row->setProperty ("facets", facets);
            rows.push_back ({ text (parsed, "savedAt"), juce::var (row) });
        }
    }
    std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.savedAt > b.savedAt; });

    juce::Array<juce::var> items;
    for (auto& r : rows)
        items.add (r.item);
    out->setProperty ("items", items);
    return juce::var (out);
}

/** {file, text} or {file, error}. */
inline juce::var item (const juce::String& name)
{
    auto* out = new juce::DynamicObject();
    out->setProperty ("file", name);
    const auto f = itemsDir().getChildFile (name);
    if (! safeFileName (name))
        out->setProperty ("error", "not a library file name");
    else if (! f.existsAsFile())
        out->setProperty ("error", "the library has no " + name);
    else
        out->setProperty ("text", f.loadFileAsString());
    return juce::var (out);
}

/**
 * Writes a new item for the page: {file, ok, error?}. Only a library item
 * that says MIDIcurator made it, under a safe name that isn't taken. The
 * write goes to a temporary file first, so a half-written item never shows.
 */
inline juce::var save (const juce::String& name, const juce::String& body)
{
    auto* out = new juce::DynamicObject();
    out->setProperty ("file", name);
    const auto fail = [&] (const juce::String& why) { out->setProperty ("ok", false); out->setProperty ("error", why); return juce::var (out); };

    if (! safeFileName (name))
        return fail ("not a library file name");
    const auto parsed = juce::JSON::parse (body);
    if (text (parsed, "envelope") != "enkerli-library-item" || text (parsed, "app") != "midicurator")
        return fail ("not a MIDIcurator library item");
    const auto dir = itemsDir();
    if (dir == juce::File())
        return fail ("no home folder to keep the library in");
    if (! dir.isDirectory() && ! dir.createDirectory().wasOk())
        return fail ("couldn't make " + dir.getFullPathName());
    const auto f = dir.getChildFile (name);
    if (f.exists())
        return fail ("the library already has " + name);
    const auto tmp = dir.getChildFile ("." + name + ".part");
    if (! tmp.replaceWithText (body, false, false, "\n"))
        return fail ("couldn't write " + f.getFullPathName());
    if (f.exists() || ! tmp.moveFileTo (f))
    {
        tmp.deleteFile();
        return fail (f.exists() ? "the library already has " + name : "couldn't write " + f.getFullPathName());
    }
    out->setProperty ("ok", true);
    return juce::var (out);
}

} // namespace enkerli::suitelib
