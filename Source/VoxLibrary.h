#pragma once
// Hazeltape by PHANTOMWAVS - vocal sample library.
// Walks the user's own sample folders (read-only), keeps every audio file that lives in a
// vocal pack or is named like a vocal, and sorts it into a category from its name and folders.
// The list is cached, so it shows up instantly; a fresh scan runs in the background.

#include <juce_core/juce_core.h>
#include <atomic>

namespace hz
{
    enum class VoxCat { Acapella = 0, AdLib, ChantChoir, Chop, Phrase, Loop, OneShot, VoxFx, Other };
    constexpr int kNumVoxCats = 9;
    juce::String voxCatName (VoxCat);

    struct VoxItem
    {
        juce::File file;
        VoxCat cat = VoxCat::Other;
        juce::String pack;      // the vocal pack (folder) it came from
        juce::String search;    // lower-case name + pack + category, for the search box
    };

    // Pure helpers (also used by the tests).
    bool looksVocal (const juce::String& lowerPath);
    VoxCat classifyVox (const juce::File& f, const juce::File& root);
    juce::String packFor (const juce::File& f, const juce::File& root);

    class VoxLibrary : private juce::Thread
    {
    public:
        VoxLibrary();
        ~VoxLibrary() override;

        juce::Array<VoxItem> items() const;
        int version() const       { return ver.load(); }
        bool scanning() const     { return isThreadRunning(); }
        juce::String status() const;
        void rescan();

        static juce::StringArray defaultRoots();   // home, /Users/Shared, plugged-in drives (the Crucial X8 is left alone)
        static juce::File cacheFile();

    private:
        void run() override;
        void loadCache();
        void saveCache (const juce::Array<VoxItem>&);

        mutable juce::CriticalSection lock;
        juce::Array<VoxItem> list;
        std::atomic<int> ver { 0 }, walked { 0 };
        juce::String lastNote;
    };
}
