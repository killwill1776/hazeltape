#include "VoxLibrary.h"
#include <set>

namespace hz
{
juce::String voxCatName (VoxCat c)
{
    switch (c)
    {
        case VoxCat::Acapella:   return "Acapellas";
        case VoxCat::AdLib:      return "Ad Libs";
        case VoxCat::ChantChoir: return "Chants & Choirs";
        case VoxCat::Chop:       return "Vocal Chops";
        case VoxCat::Phrase:     return "Phrases & Hooks";
        case VoxCat::Loop:       return "Vocal Loops";
        case VoxCat::OneShot:    return "One Shots";
        case VoxCat::VoxFx:      return "Vox FX";
        default:                 return "Other Vox";
    }
}

namespace
{
    const juce::StringArray audioExts { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg", ".m4a", ".caf" };

    bool hasAny (const juce::String& s, std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (s.contains (w)) return true;
        return false;
    }

    // One folder or file name -> category, or -1 when it says nothing.
    int catOf (const juce::String& n)
    {
        if (hasAny (n, { "acapella", "a capella", "acappella", "accapella", "a cappella", "acapela" })) return (int) VoxCat::Acapella;
        if (hasAny (n, { "adlib", "ad lib", "ad-lib", "ad_lib" }))                                         return (int) VoxCat::AdLib;
        if (hasAny (n, { "chant", "choir", "crowd", "gang vox", "gang vocal" }))                           return (int) VoxCat::ChantChoir;
        if (hasAny (n, { "vocoder", "talkbox", "vox fx", "vocal fx", "riser", "reverse", "glitch" }))      return (int) VoxCat::VoxFx;
        if (hasAny (n, { "chop", "stab", "slice", "stutter" }))                                            return (int) VoxCat::Chop;
        if (hasAny (n, { "phrase", "hook", "verse", "lyric", "spoken", "shout", "chorus" }))               return (int) VoxCat::Phrase;
        if (hasAny (n, { "loop", "bpm" }))                                                                  return (int) VoxCat::Loop;
        if (hasAny (n, { "one shot", "oneshot", "one-shot", "one_shot", " shot", "hit" }))                 return (int) VoxCat::OneShot;
        if (n == "fx" || n.startsWith ("fx ") || n.endsWith (" fx"))                                       return (int) VoxCat::VoxFx;
        return -1;
    }

    bool skipDir (const juce::File& d, const juce::StringArray& skipPaths)
    {
        const auto name = d.getFileName();
        const auto lower = name.toLowerCase();
        if (name.startsWith (".") || d.isSymbolicLink()) return true;
        if (skipPaths.contains (d.getFullPathName())) return true;
        for (auto* ext : { ".app", ".photoslibrary", ".component", ".vst3", ".vst", ".bundle", ".framework",
                           ".logicx", ".band", ".plugin", ".aaxplugin", ".xcodeproj", ".backupdb" })
            if (lower.endsWith (ext)) return true;
        return lower == "processed" || lower == "freeze" || lower == "node_modules" || lower == "site-packages" || lower == "__pycache__"
            || lower == "cmakefiles" || lower.endsWith ("_artefacts") || name == "JUCE" || lower.contains ("time machine")
            || lower == "system volume information" || lower == "$recycle.bin";
    }
}

bool looksVocal (const juce::String& p)
{
    if (p.contains ("voxengo")) return false;
    return hasAny (p, { "vocal", "vox", "acapella", "a capella", "acappella", "a cappella", "adlib", "ad lib", "ad-lib",
                        "chant", "choir", "vocoder", "talkbox", "singer", "voice", "vocalist", "lyric" });
}

VoxCat classifyVox (const juce::File& f, const juce::File& root)
{
    // the file name decides first, then its folders from the nearest one outwards
    if (auto c = catOf (f.getFileNameWithoutExtension().toLowerCase()); c >= 0) return (VoxCat) c;
    for (auto d = f.getParentDirectory(); d != root && d.getParentDirectory() != d; d = d.getParentDirectory())
        if (auto c = catOf (d.getFileName().toLowerCase()); c >= 0) return (VoxCat) c;
    return VoxCat::Other;
}

juce::String packFor (const juce::File& f, const juce::File& root)
{
    // the outermost folder (below the scan root) that is itself a vocal pack, else the grandparent folder
    juce::String best;
    for (auto d = f.getParentDirectory(); d != root && d.getParentDirectory() != d; d = d.getParentDirectory())
        if (looksVocal (d.getFileName().toLowerCase()) && catOf (d.getFileName().toLowerCase()) < 0)
            best = d.getFileName();
    if (best.isNotEmpty()) return best;
    auto p = f.getParentDirectory();
    return (p.getParentDirectory() != root ? p.getParentDirectory() : p).getFileName();
}

// ---------------------------------------------------------------- library

VoxLibrary::VoxLibrary() : juce::Thread ("Hazeltape vox scan")
{
    loadCache();
    if (list.isEmpty() || cacheFile().getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days (1))
        rescan();   // first run, or once a day so new packs show up on their own
}

VoxLibrary::~VoxLibrary() { stopThread (8000); }

juce::Array<VoxItem> VoxLibrary::items() const
{
    const juce::ScopedLock sl (lock);
    return list;
}

juce::String VoxLibrary::status() const
{
    const juce::ScopedLock sl (lock);
    const auto n = juce::String (list.size()) + " vocal samples";
    if (isThreadRunning()) return n + "  |  scanning " + juce::String (walked.load()) + " folders...";
    return lastNote.isNotEmpty() ? n + "  |  " + lastNote : n;
}

void VoxLibrary::rescan()
{
    if (! isThreadRunning()) startThread (juce::Thread::Priority::low);
}

juce::StringArray VoxLibrary::defaultRoots()
{
    juce::StringArray roots;
    roots.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName());
    if (juce::File ("/Users/Shared").isDirectory()) roots.add ("/Users/Shared");
    for (const auto& v : juce::File ("/Volumes").findChildFiles (juce::File::findDirectories, false))
    {
        const auto n = v.getFileName().toLowerCase();
        if (v.isSymbolicLink() || n.startsWith (".") || n.contains ("time machine") || n.contains ("backup")) continue;
        if (n.contains ("crucial")) continue;   // William's Crucial X8: music drive, not touched by Hazeltape
        roots.add (v.getFullPathName());
    }
    return roots;
}

juce::File VoxLibrary::cacheFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("PHANTOMWAVS").getChildFile ("Hazeltape").getChildFile ("vox-library.txt");
}

void VoxLibrary::loadCache()
{
    juce::StringArray lines;
    cacheFile().readLines (lines);
    juce::Array<VoxItem> out;
    for (auto& l : lines)
    {
        auto parts = juce::StringArray::fromTokens (l, "\t", "");
        if (parts.size() != 3) continue;
        VoxItem it;
        it.cat = (VoxCat) juce::jlimit (0, kNumVoxCats - 1, parts[0].getIntValue());
        it.pack = parts[1];
        it.file = juce::File (parts[2]);
        it.search = (it.file.getFileNameWithoutExtension() + " " + it.pack + " " + voxCatName (it.cat)).toLowerCase();
        out.add (it);
    }
    const juce::ScopedLock sl (lock);
    list = out;
    ++ver;
}

void VoxLibrary::saveCache (const juce::Array<VoxItem>& items)
{
    juce::String s;
    for (auto& it : items)
        s << (int) it.cat << "\t" << it.pack << "\t" << it.file.getFullPathName() << "\n";
    cacheFile().getParentDirectory().createDirectory();
    cacheFile().replaceWithText (s);
}

void VoxLibrary::run()
{
    walked = 0;
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    const juce::StringArray skipPaths { home.getChildFile ("Library").getFullPathName(),
                                        home.getChildFile ("Applications").getFullPathName(),
                                        home.getChildFile (".Trash").getFullPathName() };
    juce::Array<VoxItem> out;
    std::set<juce::String> seen, same;

    for (auto& path : defaultRoots())
    {
        const juce::File root (path);
        juce::Array<juce::File> stack { root };
        while (! stack.isEmpty())
        {
            if (threadShouldExit()) return;
            const auto dir = stack.removeAndReturn (stack.size() - 1);
            ++walked;
            for (const auto& f : dir.findChildFiles (juce::File::findFilesAndDirectories, false))
            {
                if (f.isDirectory()) { if (! skipDir (f, skipPaths)) stack.add (f); continue; }
                if (! audioExts.contains (f.getFileExtension().toLowerCase())) continue;
                if (! looksVocal (f.getRelativePathFrom (root).toLowerCase())) continue;
                if (! seen.insert (f.getFullPathName()).second) continue;
                if (! same.insert (f.getFileName().toLowerCase() + "|" + juce::String (f.getSize())).second) continue;   // copies
                VoxItem it;
                it.file = f;
                it.cat = classifyVox (f, root);
                it.pack = packFor (f, root);
                it.search = (f.getFileNameWithoutExtension() + " " + it.pack + " " + voxCatName (it.cat)).toLowerCase();
                out.add (it);
            }
        }
    }

    std::sort (out.begin(), out.end(), [] (const VoxItem& a, const VoxItem& b)
    {
        if (a.pack != b.pack) return a.pack.compareNatural (b.pack) < 0;
        return a.file.getFileName().compareNatural (b.file.getFileName()) < 0;
    });
    saveCache (out);
    {
        const juce::ScopedLock sl (lock);
        list = out;
        lastNote = "scanned " + juce::Time::getCurrentTime().toString (false, true, false);
    }
    ++ver;
}
}
