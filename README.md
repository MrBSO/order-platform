# Платформа управления заказами, товарами, клиентами и доставкой

Курсовой проект. C++17, MongoDB, Apache Kafka, ClickHouse, Docker.

## Этапы
- [x] 1. Анализ предметной области
- [x] 2. Архитектура и границы сервисов
- [ ] 3. Структура баз данных
- [ ] 4. Backend-сервисы (начат order-service)
- [ ] 5. События Kafka и ClickHouse
- [ ] 6. Frontend
- [ ] 7. Контейнеризация
- [ ] 8. Испытания и отказы
- [ ] 9. Пояснительная записка

## Запуск
    docker compose up --build

## Проверка
    curl -X POST localhost:8080/orders -d '{"clientId":1,"items":[{"productId":1,"qty":2}]}'
    curl -X POST localhost:8080/orders/1/status -d '{"status":"RESERVED"}'
    curl localhost:8080/orders/1
