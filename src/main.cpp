#include "house.hpp"
#include "office.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {

const char* kRoot = "/srv/smarthome";

House seedHouse() {
    House house;
    house.addDevice("living-light", "Living room light", "light");
    house.setProperty("living-light", "power", "off");
    house.setProperty("living-light", "brightness", "70");
    house.addDevice("kitchen-light", "Kitchen light", "light");
    house.setProperty("kitchen-light", "power", "off");
    house.addDevice("hall-motion", "Hall motion", "sensor");
    house.setProperty("hall-motion", "motion", "false");
    house.addDevice("front-lock", "Front door", "lock");
    house.setProperty("front-lock", "locked", "true");
    house.addDevice("thermostat", "Thermostat", "thermostat");
    house.setProperty("thermostat", "temperature", "21");
    house.setProperty("thermostat", "setpoint", "21");

    Automation motion;
    motion.id = "motion-lights";
    motion.name = "Hall motion lights";
    motion.whenAll.push_back({"hall-motion", "motion", "eq", "true"});
    motion.actions.push_back({"living-light", "power", "on"});
    motion.actions.push_back({"kitchen-light", "power", "on"});
    house.addAutomation(motion);

    Automation warm;
    warm.id = "too-warm";
    warm.name = "Cool the house";
    warm.whenAll.push_back({"thermostat", "temperature", "gt", "25"});
    warm.actions.push_back({"thermostat", "mode", "cool"});
    house.addAutomation(warm);

    Automation evening;
    evening.id = "evening-lights";
    evening.name = "Evening lights";
    evening.atMinute = 19 * 60;
    evening.actions.push_back({"living-light", "power", "on"});
    evening.actions.push_back({"living-light", "brightness", "40"});
    house.addAutomation(evening);

    Automation night;
    night.id = "good-night";
    night.name = "Good night";
    night.atMinute = 23 * 60;
    night.actions.push_back({"living-light", "power", "off"});
    night.actions.push_back({"kitchen-light", "power", "off"});
    night.actions.push_back({"front-lock", "locked", "true"});
    house.addAutomation(night);
    return house;
}

House loadOrSeed(const std::string& path) {
    std::ifstream in(path);
    if (!in) return seedHouse();
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();
    if (text.empty()) return seedHouse();
    return House::fromJson(text);
}

}  // namespace

int main(int argc, char** argv) {
    int port = 8091;
    if (argc > 1) port = std::atoi(argv[1]);
    const std::string root = kRoot;
    const std::string dataPath = root + "/data/house.json";
    const std::string webPage = root + "/web/index.html";

    Office office(loadOrSeed(dataPath), webPage, dataPath);
    try {
        office.serve(port);
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << "\n";
        return 1;
    }
    return 0;
}
