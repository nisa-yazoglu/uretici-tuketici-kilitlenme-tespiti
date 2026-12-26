#!/bin/sh
# Tüm deneyleri sırayla çalıştırır; loglar logs/, sonuçlar logs/sonuclar.csv.
set -e
cd "$(dirname "$0")/.."
mkdir -p logs
rm -f logs/sonuclar.csv
for d in deney1 deney2 deney3 deney3_kurtarmasiz deney3_guvenli deney4 deney5 deney3_izleme20 deney3_izleme500; do
    echo ">>> $d"
    ./bin/uretici_tuketici -s -l "logs/$d.log" -c logs/sonuclar.csv "config/$d.conf"
done
