# Архитектура

| Сервис | Отвечает за |
|---|---|
| order-service | клиенты, заказы, статусы, история |
| inventory-service | товары, склады, резервирование |
| delivery-service | отправления, исполнители |
| analytics-service | чтение событий из Kafka, запись в ClickHouse, отчёты |

```mermaid
flowchart LR
  UI[Frontend] --> O[order-service]
  UI --> I[inventory-service]
  UI --> D[delivery-service]
  UI --> A[analytics-service]
  O --> M[(MongoDB)]
  I --> M
  D --> M
  O --> K[[Kafka]]
  I --> K
  D --> K
  K --> O
  K --> I
  K --> D
  K --> A
  A --> C[(ClickHouse)]
```

Сервисы обмениваются событиями через Kafka. У каждого сервиса свои коллекции.

Масштабирование: сервисы не хранят состояние (после подключения MongoDB),
поэтому можно запускать несколько копий. Ключ сообщения Kafka — id заказа,
так сохраняется порядок событий одного заказа.
