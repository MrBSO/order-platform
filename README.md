# Платформа управления заказами, товарами, клиентами и доставкой

Курсовой проект. C++17, MongoDB, Apache Kafka, ClickHouse, Docker.

## Этапы
- [x] 1. Анализ предметной области
- [x] 2. Архитектура и границы сервисов
- [x] 3. Структура баз данных
- [ ] 4. Backend-сервисы (начат order-service)
- [x] 5. События Kafka и ClickHouse
- [x] 6. Frontend
- [x] 7. Контейнеризация
- [x] 8. Испытания и отказы
- [ ] 9. Пояснительная записка

## Запуск
    docker compose up --build

## Проверка
ID берётся из ответа на создание заказа.

    curl -X POST localhost:8080/orders -d '{"clientId":1,"items":[{"productId":1,"qty":2}]}'
    curl -X POST localhost:8080/orders/ID/status -d '{"status":"RESERVED"}'
    curl localhost:8080/orders/ID

## inventory-service (порт 8081)
POST /products, POST /warehouses, PUT /stock, GET /stock,
POST /reservations, DELETE /reservations/{id заказа}.

## delivery-service (порт 8082)
POST /executors, POST /shipments, GET /shipments/{id}, POST /shipments/{id}/events.

## События Kafka
order-events (пишет order), service-events (пишут inventory и delivery).
Отчёты: GET :8083/analytics/{daily,duration,products,delivery}.

Ограничение: запись в БД и отправка события не атомарны (нет outbox).

## Веб-интерфейс
http://localhost:3000

Клиенты: POST/GET :8080/clients. Состав: PUT :8080/orders/{id}/items.
