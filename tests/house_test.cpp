#include "house.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int failures = 0;

void expect(bool cond, const std::string& message) {
    if (!cond) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

Automation motionLights() {
    Automation automation;
    automation.id = "motion-lights";
    automation.name = "Motion lights";
    automation.whenAll.push_back({"hall-motion", "motion", "eq", "true"});
    automation.actions.push_back({"living-light", "power", "on"});
    automation.actions.push_back({"kitchen-light", "power", "on"});
    return automation;
}

House demoHouse() {
    House house;
    house.addDevice("hall-motion", "Hall motion", "sensor");
    house.addDevice("living-light", "Living room light", "light");
    house.addDevice("kitchen-light", "Kitchen light", "light");
    house.addDevice("front-lock", "Front door", "lock");
    house.addDevice("thermostat", "Thermostat", "thermostat");
    house.setProperty("hall-motion", "motion", "false");
    house.setProperty("living-light", "power", "off");
    house.setProperty("kitchen-light", "power", "off");
    house.setProperty("front-lock", "locked", "true");
    house.setProperty("thermostat", "temperature", "21");
    return house;
}

void testMotionTurnsLightsOnOnce() {
    House house = demoHouse();
    house.addAutomation(motionLights());

    auto fired = house.apply("hall-motion", "motion", "true");
    expect(fired.size() == 1 && fired[0].automationId == "motion-lights", "motion rising edge fires once");
    expect(house.property("living-light", "power") == "on", "living light turns on");
    expect(house.property("kitchen-light", "power") == "on", "kitchen light turns on");

    fired = house.apply("hall-motion", "motion", "true");
    expect(fired.empty(), "holding motion does not fire again");

    house.apply("hall-motion", "motion", "false");
    fired = house.apply("hall-motion", "motion", "true");
    expect(fired.size() == 1, "motion can fire again after it clears");
}

void testDisabledAutomationDoesNotFire() {
    House house = demoHouse();
    auto automation = motionLights();
    automation.enabled = false;
    house.addAutomation(automation);

    auto fired = house.apply("hall-motion", "motion", "true");
    expect(fired.empty(), "disabled automation stays quiet");
    expect(house.property("living-light", "power") == "off", "light stays off");
}

void testTemperatureOpensCooling() {
    House house = demoHouse();
    Automation automation;
    automation.id = "too-warm";
    automation.name = "Too warm";
    automation.whenAll.push_back({"thermostat", "temperature", "gt", "25"});
    automation.actions.push_back({"thermostat", "mode", "cool"});
    house.addAutomation(automation);

    auto fired = house.apply("thermostat", "temperature", "24");
    expect(fired.empty(), "24 degrees does not cool");
    expect(house.property("thermostat", "mode").empty(), "mode unset below threshold");

    fired = house.apply("thermostat", "temperature", "26");
    expect(fired.size() == 1, "crossing 25 degrees starts cooling");
    expect(house.property("thermostat", "mode") == "cool", "mode becomes cool");
}

void testEveningScheduleFiresOncePerVisit() {
    House house = demoHouse();
    Automation automation;
    automation.id = "evening";
    automation.name = "Evening lights";
    automation.atMinute = 19 * 60;
    automation.actions.push_back({"living-light", "power", "on"});
    house.addAutomation(automation);

    house.setMinuteOfDay(19 * 60 - 1);
    expect(house.tick().empty(), "minute before evening does nothing");

    house.setMinuteOfDay(19 * 60);
    auto fired = house.tick();
    expect(fired.size() == 1 && fired[0].automationId == "evening", "evening minute turns the light on");
    expect(house.property("living-light", "power") == "on", "living light is on at 19:00");
    expect(house.tick().empty(), "the same minute does not fire twice");

    house.setMinuteOfDay(19 * 60 + 1);
    house.setMinuteOfDay(19 * 60);
    fired = house.tick();
    expect(fired.size() == 1, "coming back to 19:00 can fire again");
}

void testCascadeAndToggle() {
    House house = demoHouse();
    house.addAutomation(motionLights());
    Automation follow;
    follow.id = "lights-unlock";
    follow.name = "Unlock when lights come on";
    follow.whenAll.push_back({"living-light", "power", "eq", "on"});
    follow.actions.push_back({"front-lock", "locked", "false"});
    house.addAutomation(follow);

    auto fired = house.apply("hall-motion", "motion", "true");
    expect(fired.size() == 2, "a second rule runs when the first turns a light on");
    expect(house.property("front-lock", "locked") == "false", "cascade action runs");

    house.apply("hall-motion", "motion", "false");
    house.setAutomationEnabled("motion-lights", false);
    fired = house.apply("hall-motion", "motion", "true");
    expect(fired.empty(), "turning a rule off stops it");
    expect(house.property("kitchen-light", "power") == "on", "earlier action is left as it was");
}

void testRemoveAndJsonRoundTrip() {
    House house = demoHouse();
    house.addAutomation(motionLights());
    house.setMinuteOfDay(19 * 60);
    house.removeAutomation("motion-lights");
    expect(house.automations().empty(), "removed automation is gone");

    house.addAutomation(motionLights());
    House loaded = House::fromJson(house.toJson());
    expect(loaded.devices().size() == house.devices().size(), "devices survive json");
    expect(loaded.property("thermostat", "temperature") == "21", "temperature survives json");
    expect(loaded.automations().size() == 1, "automation survives json");
    if (loaded.automations().size() == 1) {
        expect(loaded.automations()[0].actions.size() == 2, "actions survive json");
    } else {
        expect(false, "actions survive json");
    }

    auto fired = loaded.apply("hall-motion", "motion", "true");
    expect(fired.size() == 1, "loaded automation still fires");
    expect(loaded.property("kitchen-light", "power") == "on", "loaded action still runs");
}

}  // namespace

int main() {
    testMotionTurnsLightsOnOnce();
    testDisabledAutomationDoesNotFire();
    testTemperatureOpensCooling();
    testEveningScheduleFiresOncePerVisit();
    testCascadeAndToggle();
    testRemoveAndJsonRoundTrip();

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    std::cout << "ok\n";
    return EXIT_SUCCESS;
}
