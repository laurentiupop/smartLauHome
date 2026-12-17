#include "house.hpp"

#include "json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <sstream>
#include <stdexcept>

namespace {

bool parseNumber(const std::string& text, double& number) {
    if (text.empty()) return false;
    char* end = nullptr;
    number = std::strtod(text.c_str(), &end);
    return end != text.c_str() && end && *end == '\0';
}

bool compareValues(const std::string& op, const std::string& actual, const std::string& expected) {
    if (op == "eq") return actual == expected;
    if (op == "neq") return actual != expected;
    double left = 0;
    double right = 0;
    if (!parseNumber(actual, left) || !parseNumber(expected, right)) return false;
    if (op == "gt") return left > right;
    if (op == "lt") return left < right;
    if (op == "gte") return left >= right;
    if (op == "lte") return left <= right;
    return false;
}

void writeCondition(std::ostream& out, const Condition& condition) {
    out << "{\"deviceId\":\"" << escapeJson(condition.deviceId) << "\",\"key\":\"" << escapeJson(condition.key)
        << "\",\"op\":\"" << escapeJson(condition.op) << "\",\"value\":\"" << escapeJson(condition.value) << "\"}";
}

void writeAction(std::ostream& out, const Action& action) {
    out << "{\"deviceId\":\"" << escapeJson(action.deviceId) << "\",\"key\":\"" << escapeJson(action.key)
        << "\",\"value\":\"" << escapeJson(action.value) << "\"}";
}

Condition conditionFrom(const Json& json) {
    Condition condition;
    condition.deviceId = json.text("deviceId");
    condition.key = json.text("key");
    condition.op = json.text("op", "eq");
    condition.value = json.text("value");
    return condition;
}

Action actionFrom(const Json& json) {
    Action action;
    action.deviceId = json.text("deviceId");
    action.key = json.text("key");
    action.value = json.text("value");
    return action;
}

}  // namespace

void House::addDevice(std::string id, std::string name, std::string kind) {
    if (find(id)) return;
    Device device;
    device.id = std::move(id);
    device.name = std::move(name);
    device.kind = std::move(kind);
    devices_.push_back(std::move(device));
}

void House::ensureDevice(std::string id, std::string name, std::string kind) {
    if (find(id)) return;
    if (name.empty()) name = id;
    if (kind.empty()) kind = "device";
    addDevice(std::move(id), std::move(name), std::move(kind));
}

void House::setProperty(const std::string& deviceId, const std::string& key, const std::string& value) {
    writeProperty(deviceId, key, value);
}

std::string House::property(const std::string& deviceId, const std::string& key) const {
    const Device* device = find(deviceId);
    if (!device) return {};
    const auto it = device->props.find(key);
    if (it == device->props.end()) return {};
    return it->second;
}

void House::addAutomation(Automation automation) {
    for (const auto& existing : automations_) {
        if (existing.id == automation.id) return;
    }
    automations_.push_back(std::move(automation));
}

void House::setAutomationEnabled(const std::string& id, bool enabled) {
    for (auto& automation : automations_) {
        if (automation.id == id) automation.enabled = enabled;
    }
}

void House::removeAutomation(const std::string& id) {
    automations_.erase(
        std::remove_if(automations_.begin(), automations_.end(), [&](const Automation& automation) {
            return automation.id == id;
        }),
        automations_.end());
}

std::vector<Fired> House::apply(const std::string& deviceId, const std::string& key, const std::string& value) {
    const std::vector<char> before = eventSnapshot();
    writeProperty(deviceId, key, value);
    return fireNewlyTrue(before, 0);
}

void House::setMinuteOfDay(int minute) {
    if (minute == minuteOfDay_) return;
    minuteOfDay_ = minute;
    for (auto& automation : automations_) {
        if (automation.atMinute >= 0 && automation.atMinute != minute) automation.scheduleLatched = false;
    }
}

std::vector<Fired> House::tick() {
    const std::vector<char> before = eventSnapshot();
    std::vector<Fired> fired;
    std::vector<Action> actions;
    for (auto& automation : automations_) {
        if (automation.atMinute < 0) continue;
        if (minuteOfDay_ != automation.atMinute) {
            automation.scheduleLatched = false;
            continue;
        }
        if (!automation.enabled || automation.scheduleLatched || !conditionsHold(automation)) continue;
        automation.scheduleLatched = true;
        fired.push_back({automation.id, automation.name});
        remember(automation.name + " ran");
        actions.insert(actions.end(), automation.actions.begin(), automation.actions.end());
    }
    for (const auto& action : actions) writeProperty(action.deviceId, action.key, action.value);
    const std::vector<Fired> follow = fireNewlyTrue(before, 0);
    fired.insert(fired.end(), follow.begin(), follow.end());
    return fired;
}

const std::vector<Device>& House::devices() const { return devices_; }
const std::vector<Automation>& House::automations() const { return automations_; }
const std::vector<std::string>& House::events() const { return events_; }

std::string House::toJson() const {
    std::ostringstream out;
    out << "{\n  \"minuteOfDay\": " << minuteOfDay_ << ",\n  \"devices\": [";
    for (size_t i = 0; i < devices_.size(); ++i) {
        const Device& device = devices_[i];
        if (i) out << ",";
        out << "\n    {\"id\":\"" << escapeJson(device.id) << "\",\"name\":\"" << escapeJson(device.name)
            << "\",\"kind\":\"" << escapeJson(device.kind) << "\",\"lastSeen\":" << device.lastSeen << ",\"props\":{";
        bool first = true;
        for (const auto& prop : device.props) {
            if (!first) out << ",";
            first = false;
            out << "\"" << escapeJson(prop.first) << "\":\"" << escapeJson(prop.second) << "\"";
        }
        out << "}}";
    }
    out << "\n  ],\n  \"automations\": [";
    for (size_t i = 0; i < automations_.size(); ++i) {
        const Automation& automation = automations_[i];
        if (i) out << ",";
        out << "\n    {\"id\":\"" << escapeJson(automation.id) << "\",\"name\":\"" << escapeJson(automation.name)
            << "\",\"enabled\":" << (automation.enabled ? "true" : "false") << ",\"atMinute\":" << automation.atMinute
            << ",\"scheduleLatched\":" << (automation.scheduleLatched ? "true" : "false") << ",\"when\":[";
        for (size_t c = 0; c < automation.whenAll.size(); ++c) {
            if (c) out << ",";
            writeCondition(out, automation.whenAll[c]);
        }
        out << "],\"actions\":[";
        for (size_t a = 0; a < automation.actions.size(); ++a) {
            if (a) out << ",";
            writeAction(out, automation.actions[a]);
        }
        out << "]}";
    }
    out << "\n  ],\n  \"events\": [";
    for (size_t i = 0; i < events_.size(); ++i) {
        if (i) out << ",";
        out << "\"" << escapeJson(events_[i]) << "\"";
    }
    out << "]\n}\n";
    return out.str();
}

House House::fromJson(const std::string& json) {
    const Json root = parseJson(json);
    if (root.type != Json::Type::Object) throw std::runtime_error("house file must be an object");
    House house;
    house.minuteOfDay_ = root.integer("minuteOfDay", 0);
    if (const Json* devices = root.find("devices")) {
        if (devices->type != Json::Type::Array) throw std::runtime_error("devices must be a list");
        for (const Json& item : devices->a) {
            Device device;
            device.id = item.text("id");
            device.name = item.text("name");
            device.kind = item.text("kind");
            device.lastSeen = item.integer("lastSeen", 0);
            if (const Json* props = item.find("props")) {
                if (props->type != Json::Type::Object) throw std::runtime_error("props must be an object");
                for (const auto& prop : props->o) device.props[prop.first] = jsonScalar(prop.second);
            }
            if (!device.id.empty()) house.devices_.push_back(std::move(device));
        }
    }
    if (const Json* automations = root.find("automations")) {
        if (automations->type != Json::Type::Array) throw std::runtime_error("automations must be a list");
        for (const Json& item : automations->a) {
            Automation automation;
            automation.id = item.text("id");
            automation.name = item.text("name");
            automation.enabled = item.flag("enabled", true);
            automation.atMinute = item.integer("atMinute", -1);
            automation.scheduleLatched = item.flag("scheduleLatched", false);
            if (const Json* when = item.find("when")) {
                if (when->type != Json::Type::Array) throw std::runtime_error("when must be a list");
                for (const Json& condition : when->a) automation.whenAll.push_back(conditionFrom(condition));
            }
            if (const Json* actions = item.find("actions")) {
                if (actions->type != Json::Type::Array) throw std::runtime_error("actions must be a list");
                for (const Json& action : actions->a) automation.actions.push_back(actionFrom(action));
            }
            if (!automation.id.empty()) house.automations_.push_back(std::move(automation));
        }
    }
    if (const Json* events = root.find("events")) {
        if (events->type == Json::Type::Array) {
            for (const Json& event : events->a) {
                if (event.type == Json::Type::String) house.events_.push_back(event.s);
            }
        }
    }
    return house;
}

Device* House::findMutable(const std::string& id) {
    for (auto& device : devices_) {
        if (device.id == id) return &device;
    }
    return nullptr;
}

const Device* House::find(const std::string& id) const {
    for (const auto& device : devices_) {
        if (device.id == id) return &device;
    }
    return nullptr;
}

bool House::conditionsHold(const Automation& automation) const {
    for (const auto& condition : automation.whenAll) {
        if (!compareValues(condition.op, property(condition.deviceId, condition.key), condition.value)) return false;
    }
    return true;
}

std::vector<char> House::eventSnapshot() const {
    std::vector<char> snapshot;
    snapshot.reserve(automations_.size());
    for (const auto& automation : automations_) {
        snapshot.push_back(automation.enabled && automation.atMinute < 0 && conditionsHold(automation));
    }
    return snapshot;
}

std::vector<Fired> House::fireNewlyTrue(const std::vector<char>& previouslyTrue, int depth) {
    if (depth > 6) return {};
    std::vector<Fired> fired;
    std::vector<Action> actions;
    std::vector<char> now(automations_.size(), 0);
    for (size_t i = 0; i < automations_.size(); ++i) {
        const Automation& automation = automations_[i];
        const bool match = automation.enabled && automation.atMinute < 0 && conditionsHold(automation);
        now[i] = match;
        const bool was = i < previouslyTrue.size() && previouslyTrue[i];
        if (match && !was) {
            fired.push_back({automation.id, automation.name});
            remember(automation.name + " ran");
            actions.insert(actions.end(), automation.actions.begin(), automation.actions.end());
        }
    }
    if (actions.empty()) return fired;
    for (const auto& action : actions) writeProperty(action.deviceId, action.key, action.value);
    const std::vector<Fired> follow = fireNewlyTrue(now, depth + 1);
    fired.insert(fired.end(), follow.begin(), follow.end());
    return fired;
}

void House::remember(const std::string& text) {
    events_.push_back(text);
    if (events_.size() > 40) events_.erase(events_.begin(), events_.end() - 40);
}

void House::writeProperty(const std::string& deviceId, const std::string& key, const std::string& value) {
    Device* device = findMutable(deviceId);
    if (!device || key.empty()) return;
    device->props[key] = value;
    device->lastSeen = std::time(nullptr);
}
