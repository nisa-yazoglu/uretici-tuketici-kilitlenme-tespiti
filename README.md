# Üretici–Tüketici Sistemi ve Kilitlenme Tespiti

İşletim Sistemleri dersi projesi (2026–2027 Güz). C11 ve pthreads ile yazılmıştır; Linux gerektirir.

**Grup:** 80. Grup – Nisa Yazoğlu

**GitHub deposu:** https://github.com/nisa-yazoglu/uretici-tuketici-kilitlenme-tespiti

## Derleme ve çalıştırma

```sh
make              # bin/uretici_tuketici oluşturur
make run          # ödevdeki örnek yapılandırma (20 sn)
make run-detay    # aynısı, tüm olaylar ekranda
make deney        # tüm deneyler (yaklaşık 9 dakika), sonuçlar: logs/sonuclar.csv
make test         # kısa doğruluk testleri
make tsan         # ThreadSanitizer ile veri yarışı denetimi
```

Elle çalıştırma: `./bin/uretici_tuketici [-s] [-l log_dosyası] [-c sonuc.csv] config/deney3.conf`

`-s` ekrana yalnızca önemli olayları yazar; `-l` tüm olayları dosyaya kaydeder.

## Yapılandırma dosyası

| Satır | Anlamı |
|---|---|
| `A[22]` | A tamponunun boyutu |
| `t:20` | Çalışma süresi (sn) |
| `P1>A` | P1, A'ya üretir |
| `A>C1` | C1, A'dan tüketir |
| `B>C3>A` | C3, B'den tüketip A'ya üretir |
| `P1:2` | Üretim aralığı / tüketim süresi (ms); yazılmazsa 10 ms |
| `kilit:zit` | İsteğe bağlı: aktarıcılar iki kilidi iç içe alır (varsayılan `guvenli`) |
| `tut:1` | İsteğe bağlı: iç içe kipte ilk kilit elde iken geçen süre (ms) |
| `kurtarma:1` | İsteğe bağlı: kilitlenmede bir kurban geri çekilir (varsayılan 0) |
| `izleme:100` | İsteğe bağlı: kilitlenme tarama aralığı (ms) |

## Dizinler

| Yol | İçerik |
|---|---|
| `src/main.c` | Başlatma, süre denetimi, kapanış |
| `src/config.c` | Yapılandırma ayrıştırıcısı |
| `src/buffer.c` | Sınırlı tampon, mutex ve koşul değişkenleri |
| `src/producer.c`, `src/consumer.c` | Üretici; tüketici ve aktarıcı |
| `src/deadlock.c` | Bekleme grafiği ile kilitlenme tespiti ve kurtarma |
| `src/metrics.c` | Performans metrikleri ve doğrulama |
| `src/common/` | Zaman, uyku ve loglama |
| `config/` | Örnek ve deney yapılandırmaları |
| `cikti/` | Çalıştırma çıktıları |
| `docs/REPORT.pdf` | Teknik rapor |
