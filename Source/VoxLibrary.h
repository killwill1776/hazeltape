#pragma once
// Hazeltape by PHANTOMWAVS - vocal sample library.
// Walks the user's own sample folders (read-only), keeps every audio file that lives in a
// vocal pack or is named like a vocal, and sorts it into a category from its name and folders.
// The list is cached, so it shows up instantly; a fresh scan runs in the background.

#include <juce_core/juce_core.h>
#include <atomic>

namespace hz
{
    // 0-8: vocals. 9-14: ear candy (anything else worth chopping into ear candy).
    enum class VoxCat { Acapella = 0, AdLib, ChantChoir, Chop, Phrase, Loop, OneShot, VoxFx, Other,
                        FxRiser, Texture, Foley, MelodicLoop, MelodicShot, PercCandy };
    constexpr int kNumVoxCats = 15;
    constexpr int kFirstCandyCat = 9;
    inline bool isVocalCat (VoxCat c) { return (int) c < kFirstCandyCat; }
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
    // Whole decision for one file: false = leave it out (drum/bass staples, or nothing ear-candy about it).
    bool classifyAny (const juce::File& f, const juce::File& root, VoxCat& out);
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

        static juce::StringArray defaultRoots();   // home, /Users/Shared, every plugged-in drive incl. the Crucial X8 (read-only)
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
