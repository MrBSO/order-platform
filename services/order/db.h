// Небольшая обёртка над официальным C-драйвером MongoDB
#pragma once
#include <mongoc/mongoc.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

using json = nlohmann::json;

class Orders {
    mongoc_client_pool_t* pool;

    static bson_t* toBson(const json& j) {
        std::string s = j.dump();
        bson_error_t error;
        bson_t* b = bson_new_from_json(reinterpret_cast<const uint8_t*>(s.data()), s.size(), &error);
        if (!b) throw std::runtime_error(error.message);
        return b;
    }

public:
    explicit Orders(const std::string& uri) {
        mongoc_init();
        mongoc_uri_t* u = mongoc_uri_new(uri.c_str());
        if (!u) throw std::runtime_error("неверный MONGO_URI");
        pool = mongoc_client_pool_new(u);
        mongoc_uri_destroy(u);
    }

    static std::string newId() {
        bson_oid_t oid;
        bson_oid_init(&oid, nullptr);
        char text[25];
        bson_oid_to_string(&oid, text);
        return text;
    }

    void insert(const json& order) {
        bson_t* doc = toBson(order);
        mongoc_client_t* client = mongoc_client_pool_pop(pool);
        mongoc_collection_t* col = mongoc_client_get_collection(client, "shop", "orders");
        bson_error_t error;
        bool ok = mongoc_collection_insert_one(col, doc, nullptr, nullptr, &error);
        mongoc_collection_destroy(col);
        mongoc_client_pool_push(pool, client);
        bson_destroy(doc);
        if (!ok) throw std::runtime_error(error.message);
    }

    json all() {
        bson_t* filter = bson_new();
        mongoc_client_t* client = mongoc_client_pool_pop(pool);
        mongoc_collection_t* col = mongoc_client_get_collection(client, "shop", "orders");
        mongoc_cursor_t* cursor = mongoc_collection_find_with_opts(col, filter, nullptr, nullptr);
        json result = json::array();
        const bson_t* doc;
        while (mongoc_cursor_next(cursor, &doc)) {
            char* text = bson_as_relaxed_extended_json(doc, nullptr);
            result.push_back(json::parse(text));
            bson_free(text);
        }
        mongoc_cursor_destroy(cursor);
        mongoc_collection_destroy(col);
        mongoc_client_pool_push(pool, client);
        bson_destroy(filter);
        return result;
    }

    // Новый состав: заказ возвращается в NEW, чтобы склад пересчитал резерв
    bool changeItems(const std::string& id, const json& items, const json& entry) {
        bson_t* filter = toBson({{"_id", id}, {"status", "RESERVED"}});
        bson_t* update = toBson({{"$set", {{"items", items}, {"status", "NEW"}}},
                                 {"$push", {{"history", entry}}}});
        mongoc_client_t* client = mongoc_client_pool_pop(pool);
        mongoc_collection_t* col = mongoc_client_get_collection(client, "shop", "orders");
        bson_t reply;
        bson_error_t error;
        bool ok = mongoc_collection_update_one(col, filter, update, nullptr, &reply, &error);
        bson_iter_t it;
        bool changed = ok && bson_iter_init_find(&it, &reply, "modifiedCount") && bson_iter_as_int64(&it) == 1;
        bson_destroy(&reply);
        mongoc_collection_destroy(col);
        mongoc_client_pool_push(pool, client);
        bson_destroy(filter);
        bson_destroy(update);
        if (!ok) throw std::runtime_error(error.message);
        return changed;
    }

    // Возвращает null, если заказа нет
    json find(const std::string& id) {
        bson_t* filter = toBson({{"_id", id}});
        mongoc_client_t* client = mongoc_client_pool_pop(pool);
        mongoc_collection_t* col = mongoc_client_get_collection(client, "shop", "orders");
        mongoc_cursor_t* cursor = mongoc_collection_find_with_opts(col, filter, nullptr, nullptr);
        json result;
        const bson_t* doc;
        if (mongoc_cursor_next(cursor, &doc)) {
            char* text = bson_as_relaxed_extended_json(doc, nullptr);
            result = json::parse(text);
            bson_free(text);
        }
        bson_error_t error;
        bool failed = mongoc_cursor_error(cursor, &error);
        mongoc_cursor_destroy(cursor);
        mongoc_collection_destroy(col);
        mongoc_client_pool_push(pool, client);
        bson_destroy(filter);
        if (failed) throw std::runtime_error(error.message);
        return result;
    }

    // Меняет статус, только если он всё ещё равен from (защита от гонок)
    bool changeStatus(const std::string& id, const std::string& from, const json& entry) {
        bson_t* filter = toBson({{"_id", id}, {"status", from}});
        bson_t* update = toBson({{"$set", {{"status", entry["status"]}}},
                                 {"$push", {{"history", entry}}}});
        mongoc_client_t* client = mongoc_client_pool_pop(pool);
        mongoc_collection_t* col = mongoc_client_get_collection(client, "shop", "orders");
        bson_t reply;
        bson_error_t error;
        bool ok = mongoc_collection_update_one(col, filter, update, nullptr, &reply, &error);
        bson_iter_t it;
        bool changed = ok && bson_iter_init_find(&it, &reply, "modifiedCount") && bson_iter_as_int64(&it) == 1;
        bson_destroy(&reply);
        mongoc_collection_destroy(col);
        mongoc_client_pool_push(pool, client);
        bson_destroy(filter);
        bson_destroy(update);
        if (!ok) throw std::runtime_error(error.message);
        return changed;
    }
};
