#!/bin/sh
# Kısa doğruluk testleri. Kullanım: test.sh <program>
BIN=$1
DIR=$(mktemp -d)
trap 'rm -rf "$DIR"' EXIT
FAIL=0

result() { # $1: ad, $2: 0 ise başarılı
    if [ "$2" -eq 0 ]; then echo "  GEÇTİ  $1"; else echo "  KALDI  $1"; FAIL=1; fi
}

# $1: ad, $2: yapılandırma, $3: süre, $4: beklenen kilitlenme (yok|var)
run_case() {
    sed "s/^t:[0-9]*/t:$3/" "$2" > "$DIR/c.conf"
    "$BIN" -s "$DIR/c.conf" > "$DIR/out" 2>&1; rc=$?
    if grep -q "WARNING: ThreadSanitizer: data race" "$DIR/out"; then rc=1; fi
    grep -q "BAŞARILI" "$DIR/out" || rc=1
    if grep -q "TESPİT EDİLDİ" "$DIR/out"; then got=var; else got=yok; fi
    [ "$got" = "$4" ] || rc=1
    result "$1 (kilitlenme: $got)" "$rc"
    [ "$rc" -eq 0 ] || tail -n 25 "$DIR/out"
}

# $1: ad, $2: içerik -> program hata koduyla çıkmalı
bad_case() {
    printf "$2" > "$DIR/bad.conf"
    "$BIN" -s "$DIR/bad.conf" > "$DIR/out" 2>&1
    [ $? -eq 1 ]; result "hatalı girdi: $1" $?
}

run_case "örnek yapılandırma"        config/ornek.conf 3 yok
run_case "deney 1"                   config/deney1.conf 2 yok
run_case "deney 2"                   config/deney2.conf 2 yok
run_case "deney 3 (kurtarmalı)"      config/deney3.conf 4 var
run_case "deney 3 (kurtarmasız)"     config/deney3_kurtarmasiz.conf 4 var
run_case "deney 4"                   config/deney4.conf 2 yok
run_case "deney 5 (döngü, kilitlenme yok)" config/deney5.conf 4 yok
run_case "tampon kaynaklı kilitlenme" config/tampon_kilitlenmesi.conf 3 var

OK='A[5]\nt:1\nP1>A\nA>C1\nA>C2\n'
bad_case "tanımsız tampon"      "${OK}P2>X\n"
bad_case "negatif tampon"       'A[-5]\nt:1\nP1>A\nA>C1\nA>C2\n'
bad_case "sayı olmayan süre"    "${OK}P1:abc\n"
bad_case "bilinmeyen ad"        "${OK}P9:5\n"
bad_case "çift tanım"           "${OK}P1>A\n"
bad_case "üçten az iş parçacığı" 'A[5]\nt:1\nP1>A\nA>C1\n'
bad_case "süre (t) eksik"       'A[5]\nP1>A\nA>C1\nA>C2\n'
"$BIN" -s "$DIR/yok.conf" > /dev/null 2>&1; [ $? -eq 1 ]; result "hatalı girdi: olmayan dosya" $?

[ "$FAIL" -eq 0 ] && echo "Tüm testler geçti." || { echo "BAZI TESTLER KALDI"; exit 1; }
