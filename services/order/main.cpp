#include <httplib.h>
#include <cstdlib>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include "db.h"
#include "../common/db.h"
#include "../common/kafka.h"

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

// Меняет статус и сообщает об этом остальным сервисам. Возвращает код HTTP
int setStatus(Orders& db, const std::string& id, const std::string& to) {
    json order = db.find(id);
    if (order.is_null()) return 404;
    auto allowed = transitions.find(order["status"]);
    if (allowed == transitions.end() || !allowed->second.count(to)) return 409;
    if (!db.changeStatus(id, order["status"], entry(to))) return 409;
    publish("order-events", id, {{"status", to}, {"items", order["items"]}});
    return 200;
}

bool validItems(const json& items) {
    if (!items.is_array() || items.empty()) return false;
    for (const auto& item : items)
        for (const char* key : {"productId", "qty"})
            if (!item.is_object() || !item.contains(key) || !item[key].is_number_integer() ||
                item[key] < 1 || item[key] > 1000000)
                return false;
    return true;
}

int main() {
    const char* uri = std::getenv("MONGO_URI");
    Orders db(uri ? uri : "mongodb://localhost:27017");
    Db clients(uri ? uri : "mongodb://localhost:27017");
    httplib::Server server;

    server.Post("/clients", [&clients](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("id") || !body["id"].is_number_integer() ||
            !body.contains("name") || !body["name"].is_string() ||
            !body.contains("phone") || !body["phone"].is_string())
            return reply(res, 400, {{"error", "нужны id, name и phone"}});
        json client = {{"_id", body["id"]}, {"name", body["name"]}, {"phone", body["phone"]}};
        if (!clients.insert("clients", client)) return reply(res, 409, {{"error", "клиент уже есть"}});
        reply(res, 201, client);
    });

    server.Get("/clients", [&clients](const httplib::Request&, httplib::Response& res) {
        reply(res, 200, clients.find("clients"));
    });

    // Изменить состав заказа
    server.Put(R"(/orders/([0-9a-f]{24})/items)", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("items") || !validItems(body["items"]))
            return reply(res, 400, {{"error", "нужны items[{productId, qty}]"}});
        std::string id = req.matches[1].str();
        if (!db.changeItems(id, body["items"], entry("NEW")))
            return reply(res, 409, {{"error", "состав меняется только в статусе RESERVED"}});
        publish("order-events", id, {{"status", "CHANGED"}, {"items", body["items"]}});
        reply(res, 200, db.find(id));
    });

    // Ответы склада и доставки меняют статус заказа
    consume("order-service", "service-events", [&db](const json& event) {
        setStatus(db, event["orderId"], event["status"]);
    });

    // Создать заказ
    server.Post("/orders", [&db, &clients](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!body.is_object() || !body.contains("clientId") || !body.contains("items") ||
            !validItems(body["items"]))
            return reply(res, 400, {{"error", "нужны clientId и items"}});

        if (!body["clientId"].is_number_integer() || clients.find("clients", {{"_id", body["clientId"]}}).empty())
            return reply(res, 404, {{"error", "клиент не найден"}});
        json order = {{"_id", Orders::newId()}, {"clientId", body["clientId"]},
                      {"items", body["items"]}, {"status", "NEW"},
                      {"history", json::array({entry("NEW")})}};
        db.insert(order);
        publish("order-events", order["_id"], {{"status", "NEW"}, {"items", order["items"]}});
        reply(res, 201, order);
    });

    // Все заказы
    server.Get("/orders", [&db](const httplib::Request&, httplib::Response& res) {
        reply(res, 200, db.all());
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
        int code = setStatus(db, id, body["status"]);
        if (code == 404) return reply(res, 404, {{"error", "заказ не найден"}});
        if (code == 409) return reply(res, 409, {{"error", "переход запрещён"}});
        reply(res, 200, db.find(id));
    });

    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
