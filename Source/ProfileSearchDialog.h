#pragma once

#include <JuceHeader.h>
#include "Nam/ProfileLibrary.h"

// "Find profiles on this computer" (docs/plans/2026-12-11-profile-folders-design.md):
// an optional intro, then a search on a background thread
// with live counts and Cancel, then the folders found with tick boxes. "Add"
// hands the ticked folders to `onAdd`; nothing is copied.
//
// It lives in a top-level DialogWindow, so it never touches the processor: the
// editor passes the search options in and gets the folders back through `onAdd`
// (which must check the editor still exists), and closes the window when it goes.
class ProfileSearchContent : public juce::Component,
                             private juce::Timer
{
public:
    using OnAdd = std::function<void(const juce::Array<juce::File>&)>;
    // Whether a found folder adds anything (ProfileLibrary::previewLink). Runs on the
    // search thread. Folders it turns down are left out of the results and counted.
    using WorthOffering = std::function<bool(const juce::File&)>;

    ProfileSearchContent(ProfileLibrary::SearchOptions searchOptions, bool startWithIntro, OnAdd onAddFolders,
                         WorthOffering worthOfferingFolder = nullptr)
        : options(std::move(searchOptions)), onAdd(std::move(onAddFolders)), worthOffering(std::move(worthOfferingFolder))
    {
        for (auto* label : { &headline, &status })
        {
            addAndMakeVisible(*label);
            label->setJustificationType(juce::Justification::topLeft);
            label->setColour(juce::Label::textColourId, juce::Colour(0xFFDDDDDD));
        }
        headline.setFont(juce::Font(13.0f, juce::Font::bold));
        status.setFont(juce::Font(11.5f));
        status.setColour(juce::Label::textColourId, juce::Colour(0xFFAAAAAA));

        addChildComponent(viewport);
        viewport.setViewedComponent(&rows, false);
        viewport.setScrollBarsShown(true, false);

        for (auto* b : { &primaryButton, &secondaryButton })
            addAndMakeVisible(*b);

        if (startWithIntro)
            showIntro();
        else
            startSearch();
        setSize(520, 360);
    }

    ~ProfileSearchContent() override
    {
        stopTimer();
        search.stopThread(4000);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(14);
        auto buttons = r.removeFromBottom(28);
        secondaryButton.setBounds(buttons.removeFromRight(100));
        buttons.removeFromRight(8);
        primaryButton.setBounds(buttons.removeFromRight(130));
        r.removeFromBottom(10);
        headline.setBounds(r.removeFromTop(22));
        status.setBounds(r.removeFromTop(viewport.isVisible() ? 34 : 120));
        r.removeFromTop(6);
        viewport.setBounds(r);
        layoutRows();
    }

private:
    // One folder: a tick box, its name and profile count, and its full path, dimmed.
    struct Row : juce::Component
    {
        static constexpr int height = 38;
        explicit Row(const ProfileLibrary::FoundFolder& f)
        {
            addAndMakeVisible(tick);
            tick.setToggleState(true, juce::dontSendNotification);
            tick.setTooltip(f.folder.getFullPathName());
            for (auto* l : { &name, &path })
            {
                addAndMakeVisible(*l);
                l->setInterceptsMouseClicks(false, false);
                l->setMinimumHorizontalScale(1.0f);
            }
            name.setText(ProfileLibrary::folderLabel(f.folder) + "   " + juce::String(f.profiles)
                             + (f.profiles == 1 ? " profile" : " profiles"),
                         juce::dontSendNotification);
            name.setFont(juce::Font(13.0f, juce::Font::bold));
            name.setColour(juce::Label::textColourId, juce::Colour(0xFFDDDDDD));
            path.setText(f.folder.getFullPathName(), juce::dontSendNotification);
            path.setFont(juce::Font(11.0f));
            path.setColour(juce::Label::textColourId, juce::Colour(0xFF888888));
        }
        void resized() override
        {
            auto r = getLocalBounds();
            tick.setBounds(r.removeFromLeft(28).withSizeKeepingCentre(24, 24));
            name.setBounds(r.removeFromTop(20));
            path.setBounds(r.removeFromTop(16));
        }
        void mouseUp(const juce::MouseEvent&) override { tick.triggerClick(); }   // the whole row toggles
        juce::ToggleButton tick;
        juce::Label name, path;
    };

    struct Search : juce::Thread
    {
        Search() : juce::Thread("Sledge profile search") {}
        void run() override
        {
            results = ProfileLibrary::findProfileFolders(options, [this] { return threadShouldExit(); },
                                                         [this](int f, int p) { folders.store(f); profiles.store(p); });
            // A folder whose profiles are all already in Sledge would only be refused
            // on Add, so it is not offered.
            for (int i = results.size(); --i >= 0 && worthOffering != nullptr && ! threadShouldExit();)
                if (! worthOffering(results.getReference(i).folder))
                {
                    results.remove(i);
                    ++alreadyThere;
                }
            done.store(true, std::memory_order_release);
        }
        ProfileLibrary::SearchOptions options;
        WorthOffering worthOffering;
        juce::Array<ProfileLibrary::FoundFolder> results;   // read once `done`
        int alreadyThere = 0;                                // folders left out: nothing new in them
        std::atomic<int> folders { 0 }, profiles { 0 };
        std::atomic<bool> done { false };
    };

    void showIntro()
    {
        headline.setText("Find NAM profiles on this computer?", juce::dontSendNotification);
        status.setText("Sledge can look for folders that hold .nam profiles (your TONE3000 downloads, "
                       "packs you unzipped) and add them to the PROFILE browser and Randomize. Nothing "
                       "is copied or uploaded; only folder names are read.\n\nYou can do this later from "
                       "the PROFILE menu.",
                       juce::dontSendNotification);
        primaryButton.setButtonText("Search");
        primaryButton.onClick = [this] { startSearch(); };
        secondaryButton.setButtonText("Not now");
        secondaryButton.onClick = [this] { close(); };
    }

    void startSearch()
    {
        headline.setText("Searching for NAM profiles...", juce::dontSendNotification);
        status.setText({}, juce::dontSendNotification);
        primaryButton.setVisible(false);
        secondaryButton.setButtonText("Cancel");
        secondaryButton.onClick = [this] { search.signalThreadShouldExit(); };
        search.options = options;
        search.worthOffering = worthOffering;
        search.alreadyThere = 0;
        search.startThread();
        startTimer(100);
        resized();
    }

    void timerCallback() override
    {
        if (! search.done.load(std::memory_order_acquire))
        {
            status.setText(juce::String(search.folders.load()) + " folders searched, "
                               + juce::String(search.profiles.load()) + " profiles found",
                           juce::dontSendNotification);
            return;
        }
        stopTimer();
        showResults(search.threadShouldExit());
    }

    void showResults(bool cancelled)
    {
        const auto& found = search.results;
        const int alreadyThere = search.alreadyThere;
        const juce::String skippedNote = alreadyThere == 0 ? juce::String()
                                       : alreadyThere == 1 ? juce::String(" 1 folder whose profiles are all already in Sledge is not shown.")
                                                           : " " + juce::String(alreadyThere)
                                                                 + " folders whose profiles are all already in Sledge are not shown.";
        headline.setText(found.isEmpty() ? (cancelled ? "Search cancelled"
                                                      : alreadyThere > 0 ? "No new profiles found" : "No profiles found")
                                         : "Found " + juce::String(found.size())
                                               + (found.size() == 1 ? " folder" : " folders") + " with profiles",
                         juce::dontSendNotification);
        status.setText(found.isEmpty() ? "NAM profiles are captures of real amps and pedals. TONE3000 shares "
                                         "thousands of them for free: download a tone there, then drop its "
                                         ".nam files on Sledge or load them from the PROFILE menu." + skippedNote
                                       : "Ticked folders are added to the PROFILE browser. Their profiles stay "
                                         "where they are; new ones you put there show up too." + skippedNote,
                       juce::dontSendNotification);

        for (const auto& f : found)
        {
            auto* row = ticks.add(new Row(f));
            row->tick.onClick = [this] { updateAddButton(); };
            rows.addAndMakeVisible(row);
        }
        viewport.setVisible(! found.isEmpty());

        secondaryButton.setButtonText(found.isEmpty() ? "Close" : "Cancel");
        secondaryButton.onClick = [this] { close(); };
        primaryButton.setVisible(true);
        if (found.isEmpty())
        {
            // Nothing on this computer: point to where profiles come from.
            primaryButton.setButtonText("Open TONE3000");
            primaryButton.setEnabled(true);
            primaryButton.onClick = [] { ProfileLibrary::openMoreProfilesPage(); };
        }
        else
        {
            primaryButton.onClick = [this] { addTicked(); };
            updateAddButton();
        }
        resized();
    }

    void layoutRows()
    {
        const int w = juce::jmax(0, viewport.getWidth() - viewport.getScrollBarThickness());
        for (int i = 0; i < ticks.size(); ++i)
            ticks[i]->setBounds(0, i * Row::height, w, Row::height);
        rows.setSize(w, ticks.size() * Row::height);
    }

    void updateAddButton()
    {
        int n = 0;
        for (auto* t : ticks)
            n += t->tick.getToggleState() ? 1 : 0;
        primaryButton.setButtonText(n == 1 ? "Add 1 folder" : "Add " + juce::String(n) + " folders");
        primaryButton.setEnabled(n > 0);
    }

    void addTicked()
    {
        juce::Array<juce::File> chosen;
        for (int i = 0; i < ticks.size(); ++i)
            if (ticks[i]->tick.getToggleState())
                chosen.add(search.results[i].folder);
        if (onAdd != nullptr)
            onAdd(chosen);
        close();
    }

    void close()
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState(0);
    }

    ProfileLibrary::SearchOptions options;
    OnAdd onAdd;
    WorthOffering worthOffering;
    Search search;
    juce::Label headline, status;
    juce::Component rows;                         // before the viewport showing it, so it outlives it
    juce::OwnedArray<Row> ticks;                  // children of rows
    juce::Viewport viewport;
    juce::TextButton primaryButton, secondaryButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProfileSearchContent)
};
