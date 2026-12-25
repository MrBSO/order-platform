db = db.getSiblingDB("shop");
db.orders.createIndex({ clientId: 1 });
db.orders.createIndex({ status: 1 });
db.stock.createIndex({ productId: 1, warehouseId: 1 }, { unique: true });
db.shipments.createIndex({ orderId: 1 }, { unique: true });
