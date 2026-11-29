// AI-written (Claude). Review before relying on it.
// MIDI learn: links saved to "Learned Controls.json" and applied through the Mixxx control names.
// AI-written (Claude). End.

#include "control/MidiLearn.h"

#include "control/MixxxControls.h"

namespace spindeck {

juce::String LearnedLink::describe() const {
    const int channel = (status & 0x0f) + 1;
    const bool note = (status & 0xf0) == 0x90;
    return label + "  <-  " + device + (note ? "  note " : "  knob/fader ") + juce::String(number) +
            (channel > 1 ? "  (ch " + juce::String(channel) + ")" : juce::String{});
}

MidiLearn::MidiLearn(mixxx::ControlSurface& controls, juce::File store) : surface(controls), file(std::move(store)) {
    load();
    refreshDevices();
}

MidiLearn::~MidiLearn() {
    cancelPendingUpdate();
    for (auto& input : inputs) {
        if (input->device) input->device->stop();
    }
    inputs.clear();
}

void MidiLearn::Input::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) {
    if (!(m.isNoteOnOrOff() || m.isController())) return;
    {
        const std::lock_guard lock(owner.queueLock);
        if (owner.queue.size() < 4096) owner.queue.push_back({name, m});
    }
    owner.triggerAsyncUpdate();
}

void MidiLearn::refreshDevices() {
    const bool needed = !saved.empty() || waiting.has_value();
    const auto available = juce::MidiInput::getAvailableDevices();
    // Close inputs that went away (or all of them when nothing needs them).
    inputs.erase(std::remove_if(inputs.begin(), inputs.end(), [&](const auto& input) {
        const bool present = std::any_of(available.begin(), available.end(),
                [&](const auto& d) { return d.name == input->name; });
        if ((!present || !needed) && input->device) input->device->stop();
        return !present || !needed;
    }), inputs.end());
    if (!needed) return;
    for (const auto& device : available) {
        // Spin Deck's own virtual ports would only echo back.
        if (device.name.containsIgnoreCase("Spin Deck")) continue;
        const bool open = std::any_of(inputs.begin(), inputs.end(), [&](const auto& i) { return i->name == device.name; });
        if (open) continue;
        auto input = std::make_unique<Input>(*this, device.name);
        input->device = juce::MidiInput::openDevice(device.identifier, input.get());
        if (input->device) {
            input->device->start();
            inputs.push_back(std::move(input));
        }
    }
}

void MidiLearn::startLearning(const LearnTarget& target) {
    waiting = target;
    refreshDevices();
}

void MidiLearn::stopLearning() {
    waiting.reset();
    refreshDevices();
}

void MidiLearn::removeLink(std::size_t index) {
    if (index < saved.size()) {
        saved.erase(saved.begin() + static_cast<std::ptrdiff_t>(index));
        save();
        refreshDevices();
    }
}

void MidiLearn::clearLinks() {
    saved.clear();
    save();
    refreshDevices();
}

void MidiLearn::handleAsyncUpdate() {
    std::vector<Message> pending;
    {
        const std::lock_guard lock(queueLock);
        pending.swap(queue);
    }
    for (const auto& message : pending) receive(message.device, message.midi);
}

void MidiLearn::receive(const juce::String& device, const juce::MidiMessage& midi) {
    const int type = midi.isController() ? 0xb0 : 0x90; // note off counts as the note
    const int status = type | (midi.getChannel() - 1);
    const int number = midi.isController() ? midi.getControllerNumber() : midi.getNoteNumber();
    const int value = midi.isController() ? midi.getControllerValue() : (midi.isNoteOn() ? midi.getVelocity() : 0);
    if (waiting) {
        // Learn from a press or a turn, not from a button being let go.
        if (type == 0x90 && value == 0) return;
        LearnedLink link{device, status, number, waiting->group, waiting->key, waiting->label};
        saved.erase(std::remove_if(saved.begin(), saved.end(), [&](const auto& l) {
            return l.device == device && l.status == status && l.number == number;
        }), saved.end());
        saved.push_back(link);
        waiting.reset();
        save();
        if (onLearned) onLearned(link);
        return; // the next press or turn does the action
    }
    for (const auto& link : saved) {
        if (link.device == device && link.status == status && link.number == number) {
            surface.setFromMidi(link.group, link.key, value, value > 0);
        }
    }
}

void MidiLearn::load() {
    saved.clear();
    const auto parsed = juce::JSON::parse(file);
    if (const auto* list = parsed.getArray()) {
        for (const auto& item : *list) {
            LearnedLink link;
            link.device = item.getProperty("device", {}).toString();
            link.status = static_cast<int>(item.getProperty("status", 0)) & 0xff;
            link.number = static_cast<int>(item.getProperty("number", 0)) & 0x7f;
            link.group = item.getProperty("group", {}).toString();
            link.key = item.getProperty("key", {}).toString();
            link.label = item.getProperty("label", {}).toString();
            if (link.device.isNotEmpty() && link.group.isNotEmpty() && link.key.isNotEmpty()) saved.push_back(link);
        }
    }
}

void MidiLearn::save() const {
    juce::Array<juce::var> list;
    for (const auto& link : saved) {
        juce::var entry(new juce::DynamicObject());
        auto* object = entry.getDynamicObject();
        object->setProperty("device", link.device);
        object->setProperty("status", link.status);
        object->setProperty("number", link.number);
        object->setProperty("group", link.group);
        object->setProperty("key", link.key);
        object->setProperty("label", link.label);
        list.add(entry);
    }
    file.getParentDirectory().createDirectory();
    file.replaceWithText(juce::JSON::toString(juce::var(list)));
}

} // namespace spindeck
