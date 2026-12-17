#include "office.hpp"

#include "json.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace {

struct Request {
    std::string method;
    std::string path;
    std::string body;
};

bool writeAll(int fd, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool readRequest(int fd, Request& request) {
    std::string data;
    char buffer[4096];
    while (data.find("\r\n\r\n") == std::string::npos) {
        const ssize_t n = ::recv(fd, buffer, sizeof buffer, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) break;
        data.append(buffer, static_cast<size_t>(n));
        if (data.size() > 1024 * 1024) return false;
    }
    const auto headerEnd = data.find("\r\n\r\n");
    if (headerEnd == std::string::npos) return false;
    const std::string headers = data.substr(0, headerEnd);
    request.body = data.substr(headerEnd + 4);

    std::istringstream lines(headers);
    std::string requestLine;
    if (!std::getline(lines, requestLine)) return false;
    if (!requestLine.empty() && requestLine.back() == '\r') requestLine.pop_back();
    std::istringstream requestStream(requestLine);
    std::string version;
    if (!(requestStream >> request.method >> request.path >> version)) return false;
    const auto query = request.path.find('?');
    if (query != std::string::npos) request.path.erase(query);

    std::size_t contentLength = 0;
    std::string header;
    while (std::getline(lines, header)) {
        if (!header.empty() && header.back() == '\r') header.pop_back();
        const auto colon = header.find(':');
        if (colon == std::string::npos) continue;
        std::string name = header.substr(0, colon);
        for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (name == "content-length") contentLength = static_cast<std::size_t>(std::strtoul(header.c_str() + colon + 1, nullptr, 10));
    }
    while (request.body.size() < contentLength) {
        const ssize_t n = ::recv(fd, buffer, sizeof buffer, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) break;
        request.body.append(buffer, static_cast<size_t>(n));
        if (request.body.size() > 1024 * 1024) return false;
    }
    if (request.body.size() > contentLength) request.body.resize(contentLength);
    return true;
}

void sendReply(int fd, int code, const std::string& type, const std::string& body) {
    const char* reason = "OK";
    if (code == 400) reason = "Bad Request";
    else if (code == 404) reason = "Not Found";
    else if (code == 500) reason = "Internal Server Error";
    std::ostringstream out;
    out << "HTTP/1.1 " << code << " " << reason << "\r\n"
        << "Content-Type: " << type << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << body;
    writeAll(fd, out.str());
}

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) return {};
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::string errorBody(const std::string& message) {
    return "{\"error\":\"" + escapeJson(message) + "\"}";
}

std::string makeId(const House& house, const std::string& name) {
    std::string base;
    for (unsigned char c : name) {
        if (std::isalnum(c)) base.push_back(static_cast<char>(std::tolower(c)));
        else if (c == ' ' || c == '-' || c == '_') {
            if (!base.empty() && base.back() != '-') base.push_back('-');
        }
    }
    while (!base.empty() && base.back() == '-') base.pop_back();
    if (base.empty()) base = "rule";
    auto taken = [&](const std::string& id) {
        for (const auto& automation : house.automations()) {
            if (automation.id == id) return true;
        }
        return false;
    };
    std::string id = base;
    int suffix = 2;
    while (taken(id)) id = base + "-" + std::to_string(suffix++);
    return id;
}

Automation automationFrom(const House& house, const Json& body) {
    const std::string name = body.text("name");
    if (name.empty()) throw std::runtime_error("a rule needs a name");
    Automation automation;
    automation.id = body.text("id");
    if (automation.id.empty()) automation.id = makeId(house, name);
    automation.name = name;
    automation.enabled = body.flag("enabled", true);
    automation.atMinute = -1;
    if (body.find("atMinute")) automation.atMinute = body.integer("atMinute", -1);
    if (automation.atMinute < -1 || automation.atMinute >= 24 * 60) throw std::runtime_error("time must be within the day");
    if (const Json* when = body.find("when")) {
        if (when->type != Json::Type::Array) throw std::runtime_error("when must be a list");
        for (const Json& item : when->a) {
            Condition condition;
            condition.deviceId = item.text("deviceId");
            condition.key = item.text("key");
            condition.op = item.text("op", "eq");
            condition.value = item.text("value");
            if (condition.deviceId.empty() || condition.key.empty()) continue;
            automation.whenAll.push_back(condition);
        }
    }
    if (const Json* actions = body.find("actions")) {
        if (actions->type != Json::Type::Array) throw std::runtime_error("actions must be a list");
        for (const Json& item : actions->a) {
            Action action;
            action.deviceId = item.text("deviceId");
            action.key = item.text("key");
            action.value = item.text("value");
            if (action.deviceId.empty() || action.key.empty()) continue;
            automation.actions.push_back(action);
        }
    }
    if (automation.actions.empty()) throw std::runtime_error("a rule needs an action");
    if (automation.atMinute < 0 && automation.whenAll.empty()) {
        throw std::runtime_error("add a time or a device condition");
    }
    return automation;
}

}  // namespace

Office::Office(House house, std::string webPage, std::string dataPath)
    : house_(std::move(house)), webPage_(std::move(webPage)), dataPath_(std::move(dataPath)) {}

void Office::serve(int port) {
    const int server = ::socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) throw std::runtime_error("socket failed");
    const int yes = 1;
    ::setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(static_cast<uint16_t>(port));
    if (::bind(server, reinterpret_cast<sockaddr*>(&address), sizeof address) < 0) {
        ::close(server);
        throw std::runtime_error(std::string("bind failed: ") + std::strerror(errno));
    }
    if (::listen(server, 16) < 0) {
        ::close(server);
        throw std::runtime_error("listen failed");
    }
    std::cout << "House backoffice at http://127.0.0.1:" << port << "\n";
    std::thread([this] {
        while (true) {
            const std::time_t now = std::time(nullptr);
            std::tm local{};
            localtime_r(&now, &local);
            onMinute(local.tm_hour * 60 + local.tm_min);
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }).detach();
    while (true) {
        const int client = ::accept(server, nullptr, nullptr);
        if (client < 0) {
            if (errno == EINTR) continue;
            break;
        }
        handle(client);
        ::close(client);
    }
    ::close(server);
}

void Office::onMinute(int minuteOfDay) {
    std::lock_guard<std::mutex> lock(mu_);
    house_.setMinuteOfDay(minuteOfDay);
    const auto fired = house_.tick();
    if (minuteOfDay != lastSavedMinute_ || !fired.empty()) {
        lastSavedMinute_ = minuteOfDay;
        save();
    }
}

void Office::handle(int client) {
    Request request;
    if (!readRequest(client, request)) {
        sendReply(client, 400, "application/json; charset=utf-8", errorBody("could not read request"));
        return;
    }
    Reply reply;
    try {
        std::lock_guard<std::mutex> lock(mu_);
        reply = route(request.method, request.path, request.body);
    } catch (const std::exception& ex) {
        reply.code = 400;
        reply.type = "application/json; charset=utf-8";
        reply.body = errorBody(ex.what());
    }
    sendReply(client, reply.code, reply.type, reply.body);
}

Office::Reply Office::route(const std::string& method, const std::string& path, const std::string& body) {
    Reply reply;
    if (method == "GET" && path == "/") {
        reply.type = "text/html; charset=utf-8";
        reply.body = readFile(webPage_);
        if (reply.body.empty()) {
            reply.code = 500;
            reply.type = "text/plain; charset=utf-8";
            reply.body = "missing web/index.html";
        }
        return reply;
    }
    if (method == "GET" && path == "/api/house") {
        reply.body = house_.toJson();
        return reply;
    }
    if (method != "POST") {
        reply.code = 404;
        reply.body = errorBody("not found");
        return reply;
    }
    const Json json = body.empty() ? Json{} : parseJson(body);
    if (path == "/api/apply") {
        const std::string deviceId = json.text("deviceId");
        const std::string key = json.text("key");
        const std::string value = json.text("value");
        if (deviceId.empty() || key.empty()) throw std::runtime_error("deviceId and key are required");
        const std::string kind = json.text("kind", "device");
        const std::string name = json.text("name", deviceId);
        house_.ensureDevice(deviceId, name, kind);
        house_.apply(deviceId, key, value);
        save();
        reply.body = house_.toJson();
        return reply;
    }
    if (path == "/api/automations") {
        house_.addAutomation(automationFrom(house_, json));
        save();
        reply.body = house_.toJson();
        return reply;
    }
    if (path == "/api/automations/enabled") {
        const std::string id = json.text("id");
        if (id.empty() || !json.find("enabled")) throw std::runtime_error("id and enabled are required");
        house_.setAutomationEnabled(id, json.flag("enabled", true));
        save();
        reply.body = house_.toJson();
        return reply;
    }
    if (path == "/api/automations/delete") {
        const std::string id = json.text("id");
        if (id.empty()) throw std::runtime_error("id is required");
        house_.removeAutomation(id);
        save();
        reply.body = house_.toJson();
        return reply;
    }
    if (path == "/api/clock") {
        const int minute = json.integer("minuteOfDay", -1);
        if (minute < 0 || minute >= 24 * 60) throw std::runtime_error("minuteOfDay must be 0..1439");
        house_.setMinuteOfDay(minute);
        house_.tick();
        lastSavedMinute_ = minute;
        save();
        reply.body = house_.toJson();
        return reply;
    }
    reply.code = 404;
    reply.body = errorBody("not found");
    return reply;
}

void Office::save() {
    const std::string temporary = dataPath_ + ".tmp";
    {
        std::ofstream out(temporary);
        if (!out) return;
        out << house_.toJson();
    }
    std::rename(temporary.c_str(), dataPath_.c_str());
}
