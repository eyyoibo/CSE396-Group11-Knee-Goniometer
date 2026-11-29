# 830 Noktalı Breadboard Montaj Rehberi (Module 1)

> Bu dosya bir **kuş bakışı (üstten) montaj sırası** anlatır. "Hangi bacak
> nereye gidiyor" sorusunun cevabı bu dosyadaki **pin numaraları**dır;
> konumlar (kolon aralıkları) yalnızca öneridir.

Bu dosya `docs/WIRING.md`'deki pin tablosuyla **birebir uyumludur**,
yalnızca güç zinciri (sigorta, TP4056, MT3608, raylar), kondansatör
yerleşimi ve montaj sırasını ekler.

Devre: her dizde **bir** enkoder, ikisi birden **tek bir AM26LV32**'ye
bağlanır (dört alıcının dördü de kullanılır), alıcı ESP32'nin 3,3 V'u ile
beslenir.

## 0. Lehimleme gereken kısımlar (önce bunları yap)

| Parça | Ne yapılacak |
|---|---|
| AM26LV32 | Yalnızca SMD (SOIC-16) kılıfta üretiliyor. Bir **SOIC-16 → DIP-16 adaptör** karta lehimleyin: entegrenin üstündeki nokta/çentik (pin 1) adaptörde "1" yazan pede gelmeli. Önce iki karşı köşe pini, sonra kalanları bol flux ile lehimleyin; yan yana pinler arasında köprü kalmadığını multimetrenin bip modunda kontrol edin. Ardından adaptörün erkek pin dizilerini lehimleyin. |
| Her enkoderin kabloları (A, A̅, B, B̅, +V, 0 V, blendaj) | Her kablo ucuna **erkek 2,54 mm pin header** lehimleyin ve **ısı daraltmalı makaron** geçirin. Z ve Z̅ telleri kullanılmıyor; uçlarını ayrı ayrı yalıtın. |
| 2 A cam sigorta (5×20 mm) | Kablolu sigorta yuvası kullanıyorsanız lehim gerekmez; yuvayı pilin + kablosuna bağlayın. |
| 0,5 A PTC (SMD 1812, isteğe bağlı) | Breadboard'a doğrudan takılmaz: iki pedine birer kısa tek damarlı tel lehimleyip bacak gibi kullanın. PTC yoksa yerine bir jumper kablo kullanın (bkz. Adım 5). |

## 1. Montaj sırası

Kurulum boyunca pil anahtarı **kapalı**, ESP32 USB'ye **takılı değil**.

### Adım 1 — Güç zinciri (breadboard dışında)

- 18650 (+) → **2 A sigorta** → TP4056 **B+**. Sigorta pile olabildiğince
  yakın olmalı.
- 18650 (−) → TP4056 **B−**
- TP4056 **OUT+** → anahtar → MT3608 **IN+**
- TP4056 **OUT−** → MT3608 **IN−**
- **ESP32'yi ve enkoderleri henüz bağlamadan** anahtarı açın, MT3608
  çıkışını ölçün ve trimpotu çevirerek **5,00 V**'a ayarlayın. Kutudan
  çıktığı haliyle 9–12 V verebilir ve ESP32'yi yakar. Sonra anahtarı kapatın.

### Adım 2 — Raylar

- MT3608 **OUT+** → alt ray **+5 V**, **OUT−** → alt ray **GND**
- Üst ray GND ile alt ray GND'yi bir jumper ile birleştirin (tüm devrenin
  **ortak toprağı** şart).
- 100 µF elektrolitik kondansatörü 5 V rayı ile GND arasına takın:
  şeritli (−) bacak GND'ye.
- Anahtar açıkken alt + ile GND arası 5,0 V olmalı.

### Adım 3 — ESP32-DevKitC'yi yerleştir

- ESP32 `VIN` (bazı kartlarda `5V`) → alt ray **+5 V**
- ESP32 `GND` → GND rayı
- ESP32 `3V3` → üst ray **+3,3 V** (bu ray AM26LV32'yi besleyecek).
  **3V3 pinine asla 5 V vermeyin**; o pin bir çıkıştır.
- İkinci bir 100 µF'ı ESP32 VIN'e yakın, 5 V ile GND arasına takın.

### Adım 4 — AM26LV32 (iki dizin ortak alıcısı)

> **DİKKAT:** Pin sırası sezgisel değil. Pin 4 ve pin 12 **enable**
> girişleridir; çıkışlar (3, 5, 11, 13) girişlerin arasına serpiştirilmiştir.
> Tam pinout için [WIRING.md §2](WIRING.md)'ye bakın.

Adaptör kartı breadboard'un ortasındaki yarığın iki yanına oturur.

| Pin | Bağlantı |
|---|---|
| 16 (VCC) | **+3,3 V** rayı |
| 8 (GND) | GND rayı |
| **4 (G, aktif-yüksek enable)** | **+3,3 V** (sürekli aktif) |
| **12 (G̅, aktif-düşük enable)** | **GND** (sürekli aktif) |
| **2** (`1A`) | Sol diz enkoderi **A** |
| **1** (`1B`) | Sol diz enkoderi **A̅** |
| **6** (`2A`) | Sol diz enkoderi **B** |
| **7** (`2B`) | Sol diz enkoderi **B̅** |
| **10** (`3A`) | Sağ diz enkoderi **A** |
| **9** (`3B`) | Sağ diz enkoderi **A̅** |
| **14** (`4A`) | Sağ diz enkoderi **B** |
| **15** (`4B`) | Sağ diz enkoderi **B̅** |
| **3** (`1Y`) | ESP32 **GPIO 18** (sol A) |
| **5** (`2Y`) | ESP32 **GPIO 19** (sol B) |
| **11** (`3Y`) | ESP32 **GPIO 22** (sağ A) |
| **13** (`4Y`) | ESP32 **GPIO 23** (sağ B) |

**100 nF kondansatör:** pin 16 ile pin 8 arasına, entegreye olabildiğince
yakın. Çıkışlarla GPIO'lar arasına direnç veya kondansatör koymayın.

İlk enerjiden önce: pin 16 ile pin 8 arasında kısa devre olmadığını
multimetreyle ölçün. Enerji verince pin 16 ve pin 4'te 3,3 V, pin 12 ve
pin 8'de 0 V olmalı.

### Adım 5 — Enkoder beslemesi

- 0,5 A PTC'yi 5 V rayı ile boş bir kolon arasına takın; bu kolon
  enkoderlerin ortak **5 V hattı** olur. PTC yoksa aynı yere bir jumper
  takın (kablolarda kısa devre olursa 2 A sigorta atar).
- Her iki enkoderin **+V** teli bu kolona, **0 V** teli ve **blendajı**
  GND rayına.
- İki enkoder bağlıyken bu kolon ile GND arası en az 4,85 V olmalı.

### Adım 6 — (Opsiyonel) 120 Ω sonlandırma dirençleri

Kablo boyu 1,5 metreyi geçiyorsa: her diferansiyel çiftin iki girişi
arasına (pin 2↔1, 6↔7, 10↔9, 14↔15), alıcıya yakın paralel birer 120 Ω
direnç ekleyin. Dizden bele yaklaşık 1 m'lik kablo için gerekli değil.

### Adım 7 — Son kontrol, sonra firmware'i yükle

1. Tüm bağlantıları `docs/WIRING.md` tablolarıyla karşılaştırın.
2. Multimetre ile 5 V rayı / 3,3 V rayı ile GND arasında kısa devre
   olmadığını ölçün.
3. Pil anahtarı kapalıyken ESP32'yi yalnızca USB ile besleyip
   `pio run --target upload` yapın. (Pil devresini de açacaksanız ESP32
   VIN kablosunu 5 V rayından çıkarın; GND bağlı kalsın.)
4. `pio device monitor` ile her mili elle bir tam tur çevirin: o dizin
   sayımı yaklaşık ±20.000 değişmeli. Diz bükülünce açı eksiye gidiyorsa
   `include/config.h` içindeki o tarafın `*_ENCODER_DIRECTION` değerini
   ters çevirin; iki enkoder ayna simetrik takıldığı için birinin ters
   sayması normaldir.

## 2. Enkoder kabloları henüz bağlı değilse: GPIO loopback self-test

Lehim/montaj sırasında enkoder kablolarını henüz AM26LV32'ye bağlamadıysanız
(veya test amacıyla ayırdıysanız), firmware'in doğru çalıştığını **gerçek
enkoder olmadan** doğrulayabilirsiniz:

1. `include/config.h` içinde `ENABLE_QUADRATURE_SELF_TEST` değerini `1`
   yapın, yeniden flash'layın.
2. ESP32 artık **GPIO 25 (A)** ve **GPIO 26 (B)** üzerinden yazılımla
   sahte bir quadrature sinyali üretir.
3. **Önce AM26LV32 çıkış jumperlarını sökün.** Pin 3 ve pin 5'ten GPIO
   18/19'a giden kablolar takılı kalırsa, aynı hattı hem AM26LV32 hem de
   GPIO 25/26 sürmeye çalışır (sürücü çatışması). Self-test sırasında o
   GPIO'ya **yalnızca** GPIO 25/26 bağlı olmalı.
4. 2 adet jumper kabloyla **GEÇİCİ** olarak şunu bağlayın:
   - `GPIO 25 → GPIO 18` (sol enkoder A girişi gibi davranır)
   - `GPIO 26 → GPIO 19` (sol enkoder B girişi gibi davranır)
   - (Sağ enkoderi test etmek isterseniz pin 11 ve 13'ün jumperlarını
     söküp `GPIO 25 → GPIO 22`, `GPIO 26 → GPIO 23` yapın.)
5. `pio device monitor` açın: `LEFT count=...` değerinin **kendiliğinden,
   düzenli** arttığını göreceksiniz — bu, PCNT donanımının, açı hesabının
   ve terminal/Bluetooth çıkışının **yazılım tarafında doğru çalıştığının
   kanıtıdır**.
6. Test bitince `ENABLE_QUADRATURE_SELF_TEST`'i tekrar `0` yapıp,
   jumper kabloları çıkarıp gerçek AM26LV32 çıkışlarını ilgili GPIO'lara
   geri bağlayın ve yeniden flash'layın.
