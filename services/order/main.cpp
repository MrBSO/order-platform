#include <httplib.h>
#include <nlohmann/json.hpp>
#include <map>
#include <mutex>
#include <set>
#include <string>

using json = nlohmann::json;

// Пока храним в памяти, на этапе 3 заменим на MongoDB
std::map<int, json> orders;
std::mutex mtx;
int nextId = 1;

// Разрешённые переходы между статусами
const std::map<std::string, std::set<std::string>> transitions = {
    {"NEW", {"RESERVED", "CANCELLED"}},
    {"RESERVED", {"ASSIGNED", "CANCELLED"}},
    {"ASSIGNED", {"SHIPPED", "CANCELLED"}},
    {"SHIPPED", {"DELIVERED"}},
};

void reply(httplib::Response& res, int code, const json& body) {
    res.status = code;
    res.set_content(body.dump(), "application/json");
}

int main() {
    httplib::Server server;

    // Создать заказ
    server.Post("/orders", [](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("clientId") || !body.contains("items") ||
            !body["items"].is_array() || body["items"].empty())
            return reply(res, 400, {{"error", "нужны clientId и items"}});

        std::lock_guard<std::mutex> lock(mtx);
        json order = {{"id", nextId}, {"clientId", body["clientId"]},
                      {"items", body["items"]}, {"status", "NEW"},
                      {"history", {"NEW"}}};
        orders[nextId++] = order;
        reply(res, 201, order);
    });

    // Получить заказ вместе с историей
    server.Get(R"(/orders/(\d{1,9}))", [](const httplib::Request& req, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(mtx);
        auto it = orders.find(std::stoi(req.matches[1].str()));
        if (it == orders.end()) return reply(res, 404, {{"error", "заказ не найден"}});
        reply(res, 200, it->second);
    });

    // Изменить статус
    server.Post(R"(/orders/(\d{1,9})/status)", [](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("status") || !body["status"].is_string())
            return reply(res, 400, {{"error", "нужен status"}});

        std::lock_guard<std::mutex> lock(mtx);
        auto it = orders.find(std::stoi(req.matches[1].str()));
        if (it == orders.end()) return reply(res, 404, {{"error", "заказ не найден"}});

        json& order = it->second;
        std::string from = order["status"], to = body["status"];
        auto allowed = transitions.find(from);
        if (allowed == transitions.end() || !allowed->second.count(to))
            return reply(res, 409, {{"error", "переход запрещён: " + from + " -> " + to}});

        order["status"] = to;
        order["history"].push_back(to);
        reply(res, 200, order);
    });

    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
