#include <httplib.h>
#include <cstdlib>
#include <string>
#include "../common/db.h"
#include "../common/kafka.h"

void reply(httplib::Response& res, int code, const json& body) {
    res.status = code;
    res.set_content(body.dump(), "application/json");
}

// Целое число не меньше min
bool isInt(const json& body, const char* key, int min) {
    return body.is_object() && body.contains(key) && body[key].is_number_integer() &&
           body[key] >= min && body[key] <= 1000000000;
}

// Возвращает зарезервированные товары в свободный остаток
void giveBack(Db& db, const json& items) {
    for (const auto& item : items) {
        int qty = item["qty"];
        db.update("stock", {{"productId", item["productId"]}, {"warehouseId", item["warehouseId"]}},
                  {{"$inc", {{"available", qty}, {"reserved", -qty}}}});
    }
}

// Резервирует все товары заказа или ничего
json reserve(Db& db, const std::string& id, const json& items) {
    if (!db.insert("reservations", {{"_id", id}, {"status", "PENDING"}}))
        return {{"error", "для заказа уже есть резерв"}, {"exists", true}};

    json taken = json::array();
    for (const auto& item : items) {
        int qty = item["qty"];
        bool found = false;
        for (const auto& row : db.find("stock", {{"productId", item["productId"]}})) {
            // Условие и изменение выполняются атомарно: в минус уйти нельзя
            if (db.update("stock",
                          {{"productId", item["productId"]}, {"warehouseId", row["warehouseId"]},
                           {"available", {{"$gte", qty}}}},
                          {{"$inc", {{"available", -qty}, {"reserved", qty}}}})) {
                taken.push_back({{"productId", item["productId"]},
                                 {"warehouseId", row["warehouseId"]}, {"qty", qty}});
                found = true;
                break;
            }
        }
        if (!found) {
            giveBack(db, taken);
            db.remove("reservations", {{"_id", id}});
            return {{"error", "не хватает товара"}, {"productId", item["productId"]}};
        }
    }
    db.update("reservations", {{"_id", id}}, {{"$set", {{"status", "ACTIVE"}, {"items", taken}}}});
    return {{"orderId", id}, {"items", taken}};
}

// Снимает резерв: при отмене товар возвращается, при отгрузке списывается
bool closeReservation(Db& db, const std::string& id, bool shipped) {
    // Только один обработчик сможет перевести резерв из ACTIVE
    if (!db.update("reservations", {{"_id", id}, {"status", "ACTIVE"}}, {{"$set", {{"status", "CLOSING"}}}}))
        return false;
    json items = db.find("reservations", {{"_id", id}})[0]["items"];
    if (!shipped) giveBack(db, items);
    else
        for (const auto& item : items) {
            int qty = item["qty"];
            db.update("stock", {{"productId", item["productId"]}, {"warehouseId", item["warehouseId"]}},
                      {{"$inc", {{"reserved", -qty}}}});
        }
    db.remove("reservations", {{"_id", id}});
    return true;
}

int main() {
    const char* uri = std::getenv("MONGO_URI");
    Db db(uri ? uri : "mongodb://localhost:27017");
    httplib::Server server;

    server.Post("/products", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!isInt(body, "id", 1) || !body.contains("name") || !body["name"].is_string())
            return reply(res, 400, {{"error", "нужны id и name"}});
        json product = {{"_id", body["id"]}, {"name", body["name"]}};
        if (!db.insert("products", product)) return reply(res, 409, {{"error", "товар уже есть"}});
        reply(res, 201, product);
    });

    server.Get("/products", [&db](const httplib::Request&, httplib::Response& res) {
        reply(res, 200, db.find("products"));
    });

    server.Post("/warehouses", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!isInt(body, "id", 1) || !body.contains("address") || !body["address"].is_string())
            return reply(res, 400, {{"error", "нужны id и address"}});
        json warehouse = {{"_id", body["id"]}, {"address", body["address"]}};
        if (!db.insert("warehouses", warehouse)) return reply(res, 409, {{"error", "склад уже есть"}});
        reply(res, 201, warehouse);
    });

    // Задать свободный остаток товара на складе
    server.Put("/stock", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        if (!isInt(body, "productId", 1) || !isInt(body, "warehouseId", 1) || !isInt(body, "available", 0))
            return reply(res, 400, {{"error", "нужны productId, warehouseId и available"}});
        if (db.find("products", {{"_id", body["productId"]}}).empty() ||
            db.find("warehouses", {{"_id", body["warehouseId"]}}).empty())
            return reply(res, 404, {{"error", "нет такого товара или склада"}});
        db.update("stock", {{"productId", body["productId"]}, {"warehouseId", body["warehouseId"]}},
                  {{"$set", {{"available", body["available"]}}}, {"$setOnInsert", {{"reserved", 0}}}}, true);
        reply(res, 200, body);
    });

    server.Get("/stock", [&db](const httplib::Request&, httplib::Response& res) {
        reply(res, 200, db.find("stock"));
    });

    // Зарезервировать все товары заказа или ничего
    server.Post("/reservations", [&db](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, false);
        bool valid = body.is_object() && body.contains("orderId") && body["orderId"].is_string() &&
                     body.contains("items") && body["items"].is_array() && !body["items"].empty();
        if (valid)
            for (const auto& item : body["items"])
                valid = valid && isInt(item, "productId", 1) && isInt(item, "qty", 1);
        if (!valid) return reply(res, 400, {{"error", "нужны orderId и items[{productId, qty}]"}});

        std::string id = body["orderId"];
        json result = reserve(db, id, body["items"]);
        reply(res, result.contains("error") ? 409 : 201, result);
    });

    // Отменить резерв
    server.Delete(R"(/reservations/([0-9a-f]{24}))", [&db](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.matches[1].str();
        if (!closeReservation(db, id, false)) return reply(res, 404, {{"error", "активного резерва нет"}});
        reply(res, 200, {{"released", id}});
    });

    consume("inventory-service", "order-events", [&db](const json& event) {
        std::string id = event["orderId"], status = event["status"];
        if (status == "CHANGED") closeReservation(db, id, false);
        if (status == "NEW" || status == "CHANGED") {
            json result = reserve(db, id, event["items"]);
            if (!result.contains("exists"))
                publish("service-events", id, {{"status", result.contains("error") ? "CANCELLED" : "RESERVED"}});
        } else if (status == "CANCELLED" || status == "SHIPPED") {
            closeReservation(db, id, status == "SHIPPED");
        }
    });

    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
