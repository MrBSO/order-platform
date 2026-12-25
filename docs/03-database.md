# Базы данных

## MongoDB (оперативные данные, база shop)

| Коллекция | Поля | Сервис |
|---|---|---|
| clients | _id, name, phone | order |
| orders | _id, clientId, items[{productId, qty}], status, history[{status, at}] | order |
| products | _id, name, price | inventory |
| warehouses | _id, address | inventory |
| stock | productId, warehouseId, total, reserved | inventory |
| executors | _id, name | delivery |
| shipments | _id, orderId, executorId, status, events[{place, at}] | delivery |

Состав заказа и история лежат внутри документа заказа: они читаются вместе с ним.

## ClickHouse (аналитика)

- order_events: смены статусов (динамика заказов, время выполнения, доставка).
- order_items: товары в заказах (популярность).
