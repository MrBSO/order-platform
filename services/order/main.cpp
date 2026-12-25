#include <httplib.h>
#include <cstdlib>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include "db.h"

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

// Запись истории: статус и время (секунды Unix)
json entry(const std::string& status) {
    return {{"status", status}, {"at", std::time(nullptr)}};
}

int main() {
    const char* uri = std::getenv("MONGO_URI");
    Orders db(uri ? uri : "mongodb://localhost:27017");
    httplib::Server server;

    // Создать заказ
    server.Post("/orders", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("clientId") || !body.contains("items") ||
            !body["items"].is_array() || body["items"].empty())
            return reply(res, 400, {{"error", "нужны clientId и items"}});

        json order = {{"_id", Orders::newId()}, {"clientId", body["clientId"]},
                      {"items", body["items"]}, {"status", "NEW"},
                      {"history", json::array({entry("NEW")})}};
        db.insert(order);
        reply(res, 201, order);
    });

    // Получить заказ вместе с историей
    server.Get(R"(/orders/([0-9a-f]{24}))", [&db](const httplib::Request& req, httplib::Response& res) {
        json order = db.find(req.matches[1].str());
        if (order.is_null()) return reply(res, 404, {{"error", "заказ не найден"}});
        reply(res, 200, order);
    });

    // Изменить статус
    server.Post(R"(/orders/([0-9a-f]{24})/status)", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("status") || !body["status"].is_string())
            return reply(res, 400, {{"error", "нужен status"}});

        std::string id = req.matches[1].str();
        json order = db.find(id);
        if (order.is_null()) return reply(res, 404, {{"error", "заказ не найден"}});

        std::string from = order["status"], to = body["status"];
        auto allowed = transitions.find(from);
        if (allowed == transitions.end() || !allowed->second.count(to))
            return reply(res, 409, {{"error", "переход запрещён: " + from + " -> " + to}});

        if (!db.changeStatus(id, from, entry(to)))
            return reply(res, 409, {{"error", "статус уже изменён, повторите запрос"}});
        reply(res, 200, db.find(id));
    });

    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
