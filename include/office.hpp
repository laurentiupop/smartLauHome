#pragma once

#include "house.hpp"

#include <mutex>
#include <string>

class Office {
public:
    Office(House house, std::string webPage, std::string dataPath);
    void serve(int port);
    void onMinute(int minuteOfDay);

private:
    struct Reply {
        int code = 200;
        std::string type = "application/json; charset=utf-8";
        std::string body;
    };

    void handle(int client);
    Reply route(const std::string& method, const std::string& path, const std::string& body);
    void save();

    std::mutex mu_;
    House house_;
    std::string webPage_;
    std::string dataPath_;
    int lastSavedMinute_ = -1;
};
