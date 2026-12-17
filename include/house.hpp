#pragma once

#include <map>
#include <string>
#include <vector>

struct Condition {
    std::string deviceId;
    std::string key;
    std::string op;
    std::string value;
};

struct Action {
    std::string deviceId;
    std::string key;
    std::string value;
};

struct Automation {
    std::string id;
    std::string name;
    bool enabled = true;
    int atMinute = -1;
    bool scheduleLatched = false;
    std::vector<Condition> whenAll;
    std::vector<Action> actions;
};

struct Device {
    std::string id;
    std::string name;
    std::string kind;
    std::map<std::string, std::string> props;
    long long lastSeen = 0;
};

struct Fired {
    std::string automationId;
    std::string automationName;
};

class House {
public:
    void addDevice(std::string id, std::string name, std::string kind);
    void ensureDevice(std::string id, std::string name, std::string kind);
    void setProperty(const std::string& deviceId, const std::string& key, const std::string& value);
    std::string property(const std::string& deviceId, const std::string& key) const;

    void addAutomation(Automation automation);
    void setAutomationEnabled(const std::string& id, bool enabled);
    void removeAutomation(const std::string& id);

    std::vector<Fired> apply(const std::string& deviceId, const std::string& key, const std::string& value);

    void setMinuteOfDay(int minute);
    std::vector<Fired> tick();

    const std::vector<Device>& devices() const;
    const std::vector<Automation>& automations() const;
    const std::vector<std::string>& events() const;

    std::string toJson() const;
    static House fromJson(const std::string& json);

private:
    Device* findMutable(const std::string& id);
    const Device* find(const std::string& id) const;
    bool conditionsHold(const Automation& automation) const;
    std::vector<char> eventSnapshot() const;
    std::vector<Fired> fireNewlyTrue(const std::vector<char>& previouslyTrue, int depth);
    void remember(const std::string& text);
    void writeProperty(const std::string& deviceId, const std::string& key, const std::string& value);

    std::vector<Device> devices_;
    std::vector<Automation> automations_;
    std::vector<std::string> events_;
    int minuteOfDay_ = 0;
};
