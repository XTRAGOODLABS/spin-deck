#pragma once

// AI-written (Claude). Review before relying on it.
// MIDI learn: click a control in Spin Deck, then press or move a control on any MIDI controller, and the
// two are linked. Links are saved and work on top of whatever mapping the controller already uses.
// AI-written (Claude). End.

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace spindeck {

namespace mixxx {
class ControlSurface;
}

// Something on screen that a controller can be linked to, named the Mixxx way (group + key).
struct LearnTarget {
    juce::Component* component = nullptr;
    juce::String group;
    juce::String key;
    juce::String label; // what the person sees, e.g. "Deck 1 PLAY"
};

struct LearnedLink {
    juce::String device;
    int status = 0; // 0x90 note or 0xB0 control change, plus the MIDI channel
    int number = 0;
    juce::String group, key, label;
    juce::String describe() const;
};

class MidiLearn final : private juce::MidiInputCallback, private juce::AsyncUpdater {
  public:
    MidiLearn(mixxx::ControlSurface& surface, juce::File store);
    ~MidiLearn() override;

    // Opens every MIDI input while there are links or while learning. Call now and then (devices come and go).
    void refreshDevices();
    void startLearning(const LearnTarget& target);
    void stopLearning();
    bool isWaiting() const { return waiting.has_value(); }
    const std::vector<LearnedLink>& links() const { return saved; }
    void removeLink(std::size_t index);
    void clearLinks();

    std::function<void(const LearnedLink&)> onLearned; // on the message thread

  private:
    struct Message {
        juce::String device;
        juce::MidiMessage midi;
    };
    struct Input final : juce::MidiInputCallback {
        MidiLearn& owner;
        juce::String name;
        std::unique_ptr<juce::MidiInput> device;
        Input(MidiLearn& o, juce::String n) : owner(o), name(std::move(n)) {}
        void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override;
    };
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override {}
    void handleAsyncUpdate() override;
    void receive(const juce::String& device, const juce::MidiMessage& midi);
    void load();
    void save() const;

    mixxx::ControlSurface& surface;
    juce::File file;
    std::vector<LearnedLink> saved;
    std::optional<LearnTarget> waiting;
    std::vector<std::unique_ptr<Input>> inputs;
    std::mutex queueLock;
    std::vector<Message> queue;
};

} // namespace spindeck
