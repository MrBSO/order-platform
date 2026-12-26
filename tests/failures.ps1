\xEF\xBB\xBF# Испытания при отказах. Запуск из корня проекта после docker compose up -d
$h = "http://localhost"

function Post($url, $body) { Invoke-RestMethod -Method Post $url -Body $body }
function NewOrder { Post "${h}:8080/orders" '{"clientId":1,"items":[{"productId":1,"qty":1}]}' }
function Status($id) { (Invoke-RestMethod "${h}:8080/orders/$id").status }
function Total { (((Invoke-RestMethod "${h}:8083/analytics/daily").data | Measure-Object orders -Sum).Sum) }

# Ждёт условие до 90 секунд и печатает результат
function Check($name, [scriptblock]$condition) {
    $time = [Diagnostics.Stopwatch]::StartNew()
    while ($time.Elapsed.TotalSeconds -lt 90) {
        try { if (& $condition) { Write-Host ("OK    {0} ({1:N1} с)" -f $name, $time.Elapsed.TotalSeconds); return } } catch {}
        Start-Sleep -Milliseconds 500
    }
    Write-Host "FAIL  $name"
}

# Начальные данные (ошибка "уже есть" не мешает)
try { Post "${h}:8080/clients" '{"id":1,"name":"Тест","phone":"1"}' | Out-Null } catch {}
try { Post "${h}:8081/products" '{"id":1,"name":"tea"}' | Out-Null } catch {}
try { Post "${h}:8081/warehouses" '{"id":1,"address":"A"}' | Out-Null } catch {}
Invoke-RestMethod -Method Put "${h}:8081/stock" -Body '{"productId":1,"warehouseId":1,"available":1000}' | Out-Null

$o = NewOrder
Check "Обычная работа: заказ зарезервирован" { (Status $o._id) -eq "RESERVED" }

docker compose stop inventory-service
$o = NewOrder
Start-Sleep 3
Write-Host "Склад остановлен, статус: $(Status $o._id)"
docker compose start inventory-service
Check "Склад восстановлен: заказ обработан" { (Status $o._id) -eq "RESERVED" }

Start-Sleep 3
$before = Total
docker compose stop clickhouse
$o = NewOrder
Check "ClickHouse остановлен: заказы работают" { (Status $o._id) -eq "RESERVED" }
docker compose start clickhouse
Check "ClickHouse восстановлен: заказ попал в отчёт" { (Total) -gt $before }

docker compose stop kafka
$o = NewOrder
Write-Host "Kafka остановлена, статус: $(Status $o._id)"
docker compose start kafka
Check "Kafka восстановлена: событие доставлено" { (Status $o._id) -eq "RESERVED" }

# Характеристики: 20 заказов подряд
$time = [Diagnostics.Stopwatch]::StartNew()
$last = 1..20 | ForEach-Object { NewOrder } | Select-Object -Last 1
Write-Host ("Создано 20 заказов за {0:N1} с" -f $time.Elapsed.TotalSeconds)
Check "Последний из 20 заказов зарезервирован" { (Status $last._id) -eq "RESERVED" }
