// Отправка и чтение JSON-событий Kafka (librdkafka)
#pragma once
#include <librdkafka/rdkafka.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

using json = nlohmann::json;

inline rd_kafka_t* kafkaOpen(rd_kafka_type_t type, const std::string& group = "") {
    const char* servers = std::getenv("KAFKA");
    char error[256];
    rd_kafka_conf_t* conf = rd_kafka_conf_new();
    auto set = [&](const char* key, const char* value) {
        if (rd_kafka_conf_set(conf, key, value, error, sizeof(error)) != RD_KAFKA_CONF_OK)
            throw std::runtime_error(error);
    };
    set("bootstrap.servers", servers ? servers : "localhost:9092");
    if (!group.empty()) {
        set("group.id", group.c_str());
        set("auto.offset.reset", "earliest");
        set("enable.auto.commit", "false");
        set("topic.metadata.refresh.interval.ms", "3000");
    }
    rd_kafka_t* client = rd_kafka_new(type, conf, error, sizeof(error));
    if (!client) throw std::runtime_error(error);
    return client;
}

// Ключ сообщения - id заказа: события одного заказа идут по порядку
inline void publish(const std::string& topic, const std::string& orderId, json event) {
    static rd_kafka_t* producer = kafkaOpen(RD_KAFKA_PRODUCER);
    event["orderId"] = orderId;
    event["at"] = std::time(nullptr);
    std::string text = event.dump();
    auto error = rd_kafka_producev(producer, RD_KAFKA_V_TOPIC(topic.c_str()),
        RD_KAFKA_V_KEY(orderId.data(), orderId.size()),
        RD_KAFKA_V_VALUE(const_cast<char*>(text.data()), text.size()),
        RD_KAFKA_V_MSGFLAGS(RD_KAFKA_MSG_F_COPY), RD_KAFKA_V_END);
    if (error || rd_kafka_flush(producer, 5000)) std::cerr << "Kafka: событие не доставлено " << text << std::endl;
}

// Читает тему в отдельном потоке. Смещение фиксируется только после успешной обработки
inline void consume(const std::string& group, const std::string& topic, std::function<void(const json&)> handle) {
    std::thread([=] {
        rd_kafka_t* consumer = kafkaOpen(RD_KAFKA_CONSUMER, group);
        rd_kafka_poll_set_consumer(consumer);
        rd_kafka_topic_partition_list_t* topics = rd_kafka_topic_partition_list_new(1);
        rd_kafka_topic_partition_list_add(topics, topic.c_str(), RD_KAFKA_PARTITION_UA);
        rd_kafka_subscribe(consumer, topics);
        rd_kafka_topic_partition_list_destroy(topics);
        while (true) {
            rd_kafka_message_t* message = rd_kafka_consumer_poll(consumer, 1000);
            if (!message) continue;
            if (!message->err) {
                const char* data = static_cast<const char*>(message->payload);
                json event = json::parse(data, data + message->len, nullptr, false);
                while (!event.is_discarded()) {
                    try { handle(event); break; }
                    catch (const std::exception& e) {
                        std::cerr << "Повтор обработки: " << e.what() << std::endl;
                        std::this_thread::sleep_for(std::chrono::seconds(2));
                    }
                }
                rd_kafka_commit_message(consumer, message, 0);
            }
            rd_kafka_message_destroy(message);
        }
    }).detach();
}
