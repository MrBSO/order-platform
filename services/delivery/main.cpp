#include <httplib.h>
#include <cstdlib>
#include <ctime>
#include <string>
#include "../common/db.h"
#include "../common/kafka.h"

void reply(httplib::Response& res, int code, const json& body) {
    res.status = code;
    res.set_content(body.dump(), "application/json");
}

bool isText(const json& body, const char* key) {
    return body.is_object() && body.contains(key) && body[key].is_string() && body[key] != "";
}

int main() {
    const char* uri = std::getenv("MONGO_URI");
    Db db(uri ? uri : "mongodb://localhost:27017");
    httplib::Server server;

    server.Post("/executors", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!isText(body, "id") || !isText(body, "name"))
            return reply(res, 400, {{"error", "нужны строки id и name"}});
        json executor = {{"_id", body["id"]}, {"name", body["name"]}};
        if (!db.insert("executors", executor)) return reply(res, 409, {{"error", "исполнитель уже есть"}});
        reply(res, 201, executor);
    });

    // Назначить исполнителя на заказ
    server.Post("/shipments", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!isText(body, "orderId") || !isText(body, "executorId"))
            return reply(res, 400, {{"error", "нужны orderId и executorId"}});
        if (db.find("executors", {{"_id", body["executorId"]}}).empty())
            return reply(res, 404, {{"error", "исполнитель не найден"}});
        // _id отправления равен id заказа: второе отправление не создать
        json shipment = {{"_id", body["orderId"]}, {"executorId", body["executorId"]},
                         {"status", "ASSIGNED"}, {"events", json::array()}};
        if (!db.insert("shipments", shipment)) return reply(res, 409, {{"error", "отправление уже есть"}});
        publish("service-events", body["orderId"], {{"status", "ASSIGNED"}});
        reply(res, 201, shipment);
    });

    server.Get(R"(/shipments/([0-9a-f]{24}))", [&db](const httplib::Request& req, httplib::Response& res) {
        json found = db.find("shipments", {{"_id", req.matches[1].str()}});
        if (found.empty()) return reply(res, 404, {{"error", "отправление не найдено"}});
        reply(res, 200, found[0]);
    });

    // Событие доставки: ASSIGNED -> SHIPPED -> DELIVERED
    server.Post(R"(/shipments/([0-9a-f]{24})/events)", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!isText(body, "status") || !isText(body, "place") ||
            (body["status"] != "SHIPPED" && body["status"] != "DELIVERED"))
            return reply(res, 400, {{"error", "нужны place и status: SHIPPED или DELIVERED"}});
        std::string id = req.matches[1].str();
        std::string from = body["status"] == "SHIPPED" ? "ASSIGNED" : "SHIPPED";
        json event = {{"status", body["status"]}, {"place", body["place"]}, {"at", std::time(nullptr)}};
        if (!db.update("shipments", {{"_id", id}, {"status", from}},
                       {{"$set", {{"status", body["status"]}}}, {"$push", {{"events", event}}}}))
            return reply(res, 409, {{"error", "нет отправления в статусе " + from}});
        publish("service-events", id, {{"status", body["status"]}});
        reply(res, 200, db.find("shipments", {{"_id", id}})[0]);
    });

    // Отменённый заказ не доставляем
    consume("delivery-service", "order-events", [&db](const json& event) {
        if (event["status"] == "CANCELLED")
            db.remove("shipments", {{"_id", event["orderId"]}, {"status", "ASSIGNED"}});
    });

    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
