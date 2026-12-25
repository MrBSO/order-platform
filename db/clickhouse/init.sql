CREATE TABLE IF NOT EXISTS order_events (
    event_id String,
    order_id String,
    status LowCardinality(String),
    event_time DateTime
) ENGINE = MergeTree ORDER BY (order_id, event_time);

CREATE TABLE IF NOT EXISTS order_items (
    order_id String,
    product_id UInt32,
    qty UInt32,
    event_time DateTime
) ENGINE = MergeTree ORDER BY (product_id, event_time);
