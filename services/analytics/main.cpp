#include <httplib.h>
#include <map>
#include "../common/kafka.h"

// Запрос к ClickHouse по HTTP
std::string clickhouse(const std::string& query, const std::string& data = "") {
    httplib::Client client("clickhouse", 8123);
    client.set_basic_auth("app", "app");
    auto res = client.Post("/", query + "\n" + data, "text/plain");
    if (!res || res->status != 200) throw std::runtime_error(res ? res->body : "ClickHouse недоступен");
    return res->body;
}

// Готовые отчёты. uniqExact не считает повторно доставленные события
const std::map<std::string, std::string> reports = {
    {"daily", "SELECT toDate(event_time) AS day, uniqExact(order_id) AS orders "
              "FROM order_events WHERE status = 'NEW' GROUP BY day ORDER BY day"},
    {"duration", "SELECT count() AS orders, avg(seconds) AS avg_seconds FROM ("
                 "SELECT order_id, dateDiff('second', minIf(event_time, status = 'NEW'), "
                 "minIf(event_time, status = 'DELIVERED')) AS seconds FROM order_events "
                 "GROUP BY order_id HAVING countIf(status = 'DELIVERED') > 0)"},
    {"products", "SELECT product_id, sum(qty) AS total FROM "
                 "(SELECT DISTINCT order_id, product_id, qty FROM order_items) "
                 "WHERE order_id NOT IN (SELECT order_id FROM order_events WHERE status = 'CANCELLED') "
                 "GROUP BY product_id ORDER BY total DESC LIMIT 10"},
    {"delivery", "SELECT uniqExactIf(order_id, status = 'SHIPPED') AS shipped, "
                 "uniqExactIf(order_id, status = 'DELIVERED') AS delivered, "
                 "uniqExactIf(order_id, status = 'CANCELLED') AS cancelled FROM order_events"},
};

int main() {
    consume("analytics-service", "order-events", [](const json& event) {
        json row = {{"event_id", event["orderId"].get<std::string>() + "-" + event["status"].get<std::string>()},
                    {"order_id", event["orderId"]}, {"status", event["status"]}, {"event_time", event["at"]}};
        clickhouse("INSERT INTO order_events FORMAT JSONEachRow", row.dump());
        if (event["status"] == "CHANGED")  // старый состав заменяется новым
            clickhouse("DELETE FROM order_items WHERE order_id = '" + event["orderId"].get<std::string>() + "'");
        else if (event["status"] != "NEW") return;
        std::string rows;
        for (const auto& item : event["items"])
            rows += json({{"order_id", event["orderId"]}, {"product_id", item["productId"]},
                          {"qty", item["qty"]}, {"event_time", event["at"]}}).dump() + "\n";
        clickhouse("INSERT INTO order_items FORMAT JSONEachRow", rows);
    });

    httplib::Server server;
    server.Get(R"(/analytics/(\w+))", [](const httplib::Request& req, httplib::Response& res) {
        auto report = reports.find(req.matches[1].str());
        if (report == reports.end()) { res.status = 404; return; }
        res.set_content(clickhouse(report->second + " FORMAT JSON"), "application/json");
    });
    return server.listen("0.0.0.0", 8080) ? 0 : 1;
}
