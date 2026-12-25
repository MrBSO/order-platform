// Простая обёртка над C-драйвером MongoDB: документы передаются как JSON
#pragma once
#include <mongoc/mongoc.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

using json = nlohmann::json;

class Db {
    mongoc_client_pool_t* pool;

    static bson_t* toBson(const json& j) {
        std::string s = j.dump();
        bson_error_t error;
        bson_t* b = bson_new_from_json(reinterpret_cast<const uint8_t*>(s.data()), s.size(), &error);
        if (!b) throw std::runtime_error(error.message);
        return b;
    }

    // Берёт соединение из пула и возвращает его обратно
    struct Collection {
        mongoc_client_pool_t* pool;
        mongoc_client_t* client;
        mongoc_collection_t* col;
        Collection(mongoc_client_pool_t* p, const std::string& name)
            : pool(p), client(mongoc_client_pool_pop(p)),
              col(mongoc_client_get_collection(client, "shop", name.c_str())) {}
        ~Collection() {
            mongoc_collection_destroy(col);
            mongoc_client_pool_push(pool, client);
        }
    };

public:
    explicit Db(const std::string& uri) {
        mongoc_init();
        mongoc_uri_t* u = mongoc_uri_new(uri.c_str());
        if (!u) throw std::runtime_error("неверный MONGO_URI");
        pool = mongoc_client_pool_new(u);
        mongoc_uri_destroy(u);
    }

    // false, если документ с таким ключом уже есть
    bool insert(const std::string& name, const json& document) {
        Collection c(pool, name);
        bson_t* doc = toBson(document);
        bson_error_t error;
        bool ok = mongoc_collection_insert_one(c.col, doc, nullptr, nullptr, &error);
        bson_destroy(doc);
        if (!ok && error.code != 11000) throw std::runtime_error(error.message);
        return ok;
    }

    json find(const std::string& name, const json& query = json::object()) {
        Collection c(pool, name);
        bson_t* filter = toBson(query);
        mongoc_cursor_t* cursor = mongoc_collection_find_with_opts(c.col, filter, nullptr, nullptr);
        json result = json::array();
        const bson_t* doc;
        while (mongoc_cursor_next(cursor, &doc)) {
            char* text = bson_as_relaxed_extended_json(doc, nullptr);
            result.push_back(json::parse(text));
            bson_free(text);
        }
        bson_error_t error;
        bool failed = mongoc_cursor_error(cursor, &error);
        mongoc_cursor_destroy(cursor);
        bson_destroy(filter);
        if (failed) throw std::runtime_error(error.message);
        return result;
    }

    // Атомарно меняет один документ; true, если подходящий нашёлся
    bool update(const std::string& name, const json& query, const json& change, bool upsert = false) {
        Collection c(pool, name);
        bson_t* filter = toBson(query);
        bson_t* upd = toBson(change);
        bson_t* opts = toBson({{"upsert", upsert}});
        bson_t reply;
        bson_error_t error;
        bool ok = mongoc_collection_update_one(c.col, filter, upd, opts, &reply, &error);
        bson_iter_t it;
        bool matched = ok && ((bson_iter_init_find(&it, &reply, "matchedCount") && bson_iter_as_int64(&it) > 0) ||
                              (bson_iter_init_find(&it, &reply, "upsertedCount") && bson_iter_as_int64(&it) > 0));
        bson_destroy(&reply);
        bson_destroy(filter);
        bson_destroy(upd);
        bson_destroy(opts);
        if (!ok) throw std::runtime_error(error.message);
        return matched;
    }

    void remove(const std::string& name, const json& query) {
        Collection c(pool, name);
        bson_t* filter = toBson(query);
        bson_error_t error;
        bool ok = mongoc_collection_delete_one(c.col, filter, nullptr, nullptr, &error);
        bson_destroy(filter);
        if (!ok) throw std::runtime_error(error.message);
    }
};
