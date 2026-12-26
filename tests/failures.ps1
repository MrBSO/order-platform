# Failure tests. Run from the project root after: docker compose up -d
$h = "http://localhost"

function Post($url, $body) { Invoke-RestMethod -Method Post $url -Body $body }
function NewOrder { Post "${h}:8080/orders" '{"clientId":1,"items":[{"productId":1,"qty":1}]}' }
function Status($id) { (Invoke-RestMethod "${h}:8080/orders/$id").status }
function Total { (((Invoke-RestMethod "${h}:8083/analytics/daily").data | Measure-Object orders -Sum).Sum) }

# Waits up to 90 seconds for the condition and prints the result
function Check($name, [scriptblock]$condition) {
    $time = [Diagnostics.Stopwatch]::StartNew()
    while ($time.Elapsed.TotalSeconds -lt 90) {
        try { if (& $condition) { Write-Host ("OK    {0} ({1:N1} s)" -f $name, $time.Elapsed.TotalSeconds); return } } catch {}
        Start-Sleep -Milliseconds 500
    }
    Write-Host "FAIL  $name"
}

# Test data ("already exists" errors are fine)
try { Post "${h}:8080/clients" '{"id":1,"name":"Test","phone":"1"}' | Out-Null } catch {}
try { Post "${h}:8081/products" '{"id":1,"name":"tea"}' | Out-Null } catch {}
try { Post "${h}:8081/warehouses" '{"id":1,"address":"A"}' | Out-Null } catch {}
Invoke-RestMethod -Method Put "${h}:8081/stock" -Body '{"productId":1,"warehouseId":1,"available":1000}' | Out-Null

$o = NewOrder
Check "Normal work: order reserved" { (Status $o._id) -eq "RESERVED" }

docker compose stop inventory-service
$o = NewOrder
Start-Sleep 3
Write-Host "Inventory stopped, status: $(Status $o._id)"
docker compose start inventory-service
Check "Inventory restored: order processed" { (Status $o._id) -eq "RESERVED" }

Start-Sleep 3
$before = Total
docker compose stop clickhouse
$o = NewOrder
Check "ClickHouse stopped: orders still work" { (Status $o._id) -eq "RESERVED" }
docker compose start clickhouse
Check "ClickHouse restored: order is in report" { (Total) -gt $before }

docker compose stop kafka
$o = NewOrder
Write-Host "Kafka stopped, status: $(Status $o._id)"
docker compose start kafka
Check "Kafka restored: event delivered" { (Status $o._id) -eq "RESERVED" }

# Performance: 20 orders in a row
$time = [Diagnostics.Stopwatch]::StartNew()
$last = 1..20 | ForEach-Object { NewOrder } | Select-Object -Last 1
Write-Host ("20 orders created in {0:N1} s" -f $time.Elapsed.TotalSeconds)
Check "Last of 20 orders reserved" { (Status $last._id) -eq "RESERVED" }
