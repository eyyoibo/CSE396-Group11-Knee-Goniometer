# 830 Noktalı Breadboard Montaj Rehberi (Module 1)

> Yukarıdaki görsel bir **kuş bakışı (üstten) şema**dır — breadboard'ların
> gerçek 3D görünümü, her tutturma deliğini tek tek çizmek anlaşılırlığı
> bozacağı için elektronik tasarımda hep bu şekilde (Fritzing/Tinkercad
> tarzı) belgelenir. "Hangi bacak nereye gidiyor" sorusunun cevabı bu
> dosyadaki **kolon/pin numaraları**dır, görseldeki kutular sadece
> "nerede durduğu"nu gösterir.

Bu dosya `docs/WIRING.md`'deki pin tablosuyla **birebir uyumludur**,
sadece güç dağıtımı (sigorta, raylar), kondansatör yerleşimi ve montaj
sırasını ekler.

## 0. Lehimleme gereken kısımlar (önce bunları yap)

| Parça | Ne yapılacak |
|---|---|
| Her encoder'ın 6 kablosu (A+, A-, B+, B-, VCC, GND) | Her kablo ucuna tek tek **erkek 2.54mm pin header** lehimleyin, böylece breadboard deliğine direkt takılabilir hale gelir. Lehim sonrası her pine küçük bir **ısı daraltmalı makaron** geçirin, kısa devreyi önler. |
| Sigorta | Eğer aksiyel (iki ince bacaklı, cam/seramik gövde) tip ise bacakları breadboard deliğine direkt girer, lehim gerekmez. Bıçak tipi (otomotiv tarzı) ise bacaklarına 2 kısa jumper kablo lehimleyin. |
| AM26C32 | Elinizdeki DIP-16 (bacaklı, doğrudan breadboard'a takılan) paket ise **lehim gerekmez**. SMD ise bir DIP adaptör karta lehimlemeniz gerekir — hangi paket olduğunu önce kontrol edin. |

## 1. Montaj sırası

### Adım 1 — Güç rayları (hiçbir IC/ESP32 takılı değilken)

- Pil paketinin (+) ucu → **sigorta** → üst ray **+5V**
- Pil paketinin (−) ucu → üst ray **GND**
- Üst ray GND ile alt ray GND'yi bir jumper kabloyla birbirine bağlayın
  (tüm devrenin **ortak toprağı** olması şart).
- Bu aşamada multimetre ile üst ray (+5V) ile GND arasında **kısa devre
  olmadığını** ölçün (pil takmadan önce!).

### Adım 2 — ESP32-DevKitC'yi yerleştir

Kolon ~1-19 arası, iki pin sırası orta yarığa binecek şekilde oturtun.

- ESP32 `VIN` (bazı kartlarda `5V`) pini → üst ray **+5V**
- ESP32 `GND` pini → GND rayı
- ESP32 `3V3` pini → alt ray **+3.3V** (bu ray artık AM26C32'leri besleyecek)

### Adım 3 — AM26C32 #1 (SOL diz alıcısı), kolon ~25-32

> **DİKKAT:** AM26C32'nin pin sırası sezgisel değil. Pin 4 ve pin 12
> **enable** girişleridir, pin 5 ise bir **çıkış**tır. Encoder'ın B+ / B−
> çiftini pin 4 / pin 5'e bağlamayın — tam pinout için
> [WIRING.md §2](WIRING.md)'ye bakın.

| Pin | Bağlantı |
|---|---|
| 16 (VCC) | alt ray **+3.3V** |
| 8 (GND) | GND rayı |
| **4 (G, aktif-yüksek enable)** | **+3.3V** (sürekli aktif) |
| **12 (G, aktif-düşük enable)** | **GND** (sürekli aktif) |
| **2** (`1A`, A+) | Sol encoder **A+** kablosu |
| **1** (`1B`, A−) | Sol encoder **A−** kablosu |
| **6** (`2A`, B+) | Sol encoder **B+** kablosu |
| **7** (`2B`, B−) | Sol encoder **B−** kablosu |
| **3** (`1Y`, A çıkış TTL) | ESP32 **GPIO 34** |
| **5** (`2Y`, B çıkış TTL) | ESP32 **GPIO 35** |

Kullanılmayan pinler (9, 10, 11, 13, 14, 15) **boşta kalacak** — hiçbirini
GND'ye veya VCC'ye bağlamayın (11 ve 13 birer çıkıştır, GND'ye bağlamak
kısa devre olur).

**100nF kondansatör:** VCC (pin 16) ve GND (pin 8) hatlarını jumperla
2 boş kolona getirin, kondansatörün 2 bacağını o 2 kolona takın
(VCC-GND arasında, IC'ye mümkün olduğunca yakın).

Sol encoder'ın VCC kablosu → üst ray **+5V**, GND kablosu → GND rayı.

### Adım 4 — AM26C32 #2 (SAĞ diz alıcısı), kolon ~40-47

Aynı tablo, sadece çıkışlar farklı pine gidiyor:

- Pin **3** (`1Y`) → ESP32 **GPIO 32**
- Pin **5** (`2Y`) → ESP32 **GPIO 33**
- Diğer tüm bağlantılar (VCC/GND/enable/100nF/encoder kabloları) Adım 3 ile
  aynı mantık, sadece "sağ encoder" kablolarıyla.

### Adım 5 — (Opsiyonel) 120Ω sonlandırma dirençleri

Kablo boyu 1.5 metreyi geçiyorsa: A+/A− arasına ve B+/B− arasına,
encoder tarafında (AM26C32 girişine yakın) paralel birer 120Ω direnç
ekleyin. Kısa kablo (<1.5m) için gerekli değil, atlayabilirsiniz.

### Adım 6 — Son kontrol, sonra ESP32'yi yükle

1. Gözle tüm bağlantıları `docs/WIRING.md` tablosuyla tekrar karşılaştırın.
2. Multimetre ile üst ray (+5V) / alt ray (+3.3V) ile GND arasında kısa
   devre olmadığını ölçün.
3. Pili henüz takmadan, sadece USB ile besleyip `pio run --target upload`
   yapın.

## 2. Encoder kabloları henüz bağlı değilse: GPIO loopback self-test

Lehim/montaj sırasında encoder kablolarını henüz AM26C32'ye bağlamadıysanız
(veya test amacıyla ayırdıysanız), firmware'in doğru çalıştığını **gerçek
encoder olmadan** doğrulayabilirsiniz:

1. `include/config.h` içinde `ENABLE_QUADRATURE_SELF_TEST` değerini `1`
   yapın, yeniden flash'layın.
2. ESP32 artık **GPIO 25 (A)** ve **GPIO 26 (B)** üzerinden yazılımla
   sahte bir quadrature sinyali üretir (gerçek encoder yerine).
3. **Önce AM26C32 çıkış jumperlarını sökün.** Pin 3 ve pin 5'ten GPIO
   34/35'e giden kablolar takılı kalırsa, aynı hattı hem AM26C32 hem de
   GPIO 25/26 sürmeye çalışır (sürücü çatışması). Self-test sırasında o
   GPIO'ya **sadece** GPIO 25/26 bağlı olmalı.
4. 2 adet jumper kabloyla **GEÇİCİ** olarak şunu bağlayın:
   - `GPIO 25 → GPIO 34` (sol encoder A girişi gibi davranır)
   - `GPIO 26 → GPIO 35` (sol encoder B girişi gibi davranır)
   - (Sağ encoder'ı test etmek isterseniz `GPIO 25 → GPIO 32`,
     `GPIO 26 → GPIO 33` yapın.)
5. `pio device monitor` açın: `LEFT count=...` değerinin **kendiliğinden,
   düzenli** arttığını göreceksiniz — bu PCNT donanımının, açı hesabının
   ve terminal/Bluetooth çıkışının **yazılım tarafında doğru çalıştığının
   kanıtı**, hiçbir encoder veya AM26C32 bağlı olmadan.
6. Test bitince `ENABLE_QUADRATURE_SELF_TEST`'i tekrar `0` yapıp,
   jumper kabloları çıkarıp gerçek AM26C32 çıkışlarını
   (**pin 3** → A, **pin 5** → B) ilgili GPIO'ya geri bağlayın,
   yeniden flash'layın.

Bu sayede "encoder hattını kestim, ESP32'ye bağlayacağım ama şu an test
edemiyorum" durumunda bile firmware'in sağlam olduğundan emin olabilirsiniz.
