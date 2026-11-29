# Module 1 - Yarın İçin Yol Haritası

Bu dosya, Module 1'i (ESP32 firmware) bitirmek için izlenecek adımları,
hangi dosyaya ne yazılacağını ve GitHub push/pull akışını özetler.
Kod içindeki yorumlar İngilizce (proje kuralı - bkz. `CONTRIBUTING.md` §5),
bu plan dosyası ise ekip içi çalışma kolaylığı için Türkçe.

## 0. Şu an nerede duruyoruz?

- `src/main.c`: PCNT (encoder okuma), CRC-16, açı hesaplama, Bluetooth SPP
  başlatma ve 50 Hz gönderim görevi **taslak olarak yazıldı**. Kod derlenecek
  şekilde tasarlandı ama **gerçek kart üzerinde hiç test edilmedi**.
- `include/config.h`: Tüm GPIO pin numaraları ve ayarlar burada toplandı.
  Breadboard bağlantısı `docs/WIRING.md` ile **aynı pinleri** kullanıyor
  (Sol encoder: GPIO 18/19, Sağ encoder: GPIO 22/23; tek AM26LV32). Gerçek bağlantıda pin
  değişirse **sadece bu dosyayı** güncellemek yeterli.
- `src/CMakeLists.txt` ve `sdkconfig.defaults` eklendi: bunlar olmadan
  `pio run` muhtemelen derleme hatası veya Bluetooth'un gerçekten açılmaması
  gibi sorunlar veriyordu (build_flags ile Bluetooth Kconfig seçeneği
  **açılmıyordu**, çünkü ESP-IDF bunu `-D` makrosuyla değil `sdkconfig` ile
  yönetiyor).
- Kodun içinde `TODO(bench)` yazan yerler = **sadece gerçek kartla**
  doğrulanabilecek kısımlar (elektronik bağlı olduğu için şimdilik dokunmadık).

## 1. Kart elimize geçince ilk yapılacaklar (issue_01 + issue_02)

0. Breadboard montajı için **adım adım, kolon numaralı** sırayı
   [docs/BREADBOARD_ASSEMBLY.md](BREADBOARD_ASSEMBLY.md)'de bulabilirsiniz
   (güç rayları, sigorta, 100nF kondansatör yerleşimi, lehimleme notları,
   ve encoder kabloları henüz bağlı değilken firmware'i test etme yöntemi).
1. `pio run` ile derlemeyi dene, derleme hatası varsa önce onu çöz.
2. `pio run --target upload` ile ESP32'ye yükle.
3. `pio device monitor --baud 115200` ile log'ları izle.
   - Bluetooth eşleşmesine **hiç gerek yok**: `debug_print_task` (bkz. `src/main.c`)
     her 200ms'de bir sol/sağ sayım + açıyı doğrudan bu USB-serial ekranına
     yazdırır. Yani kartı takıp bu komutu çalıştırır çalıştırmaz, encoder'ı
     elle çevirdiğinizde ekranda anlık olarak
     `LEFT  count=   123 angle=  2.21 deg | RIGHT count=     0 angle=  0.00 deg`
     benzeri satırların değiştiğini görmelisiniz. Değişmiyorsa sorun kablolama
     veya pin eşleşmesindedir (adım 4'e bakın).
4. Encoder'ı elle yavaşça 1 tam tur çevir, loglarda/serial'de
   `pcnt_get_counts()` çıkışının yaklaşık **20000** artması gerekiyor
   (issue_01 kabul kriteri). Uymuyorsa:
   - **İlk bakılacak yer AM26LV32 pin numaraları.** Bu entegrenin pin sırası
     sezgisel değil: pin 4 ve pin 12 **enable**, pin 5 ise bir **çıkış**tır.
     Doğru tablo [WIRING.md §2](WIRING.md)'de — eski bir çıktı/not
     kullanmayın.
   - A/B kanalları karışmış olabilir -> `include/config.h`'daki pin
     numaralarını kontrol et.
   - Diz bükülünce açı eksiye gidiyorsa `config.h`'daki o tarafın
     `LEFT_ENCODER_DIRECTION` / `RIGHT_ENCODER_DIRECTION` değerini ters
     çevir. İki enkoder ayna simetrik takıldığı için birinin ters sayması
     normaldir; kod tarafında başka bir şey değiştirmeye gerek yok.
   - Dişli iki eklemli dizlik seçildiyse `KNEE_ANGLE_PER_ENCODER_ANGLE`
     değerini `2.0f` yap.
5. Multimetre/osiloskopla AM26LV32 çıkışlarının (pin 3, 5, 11, 13) 3.3V
   seviyesinde olduğunu doğrula, `docs/WIRING.md`'yi gerçek bağlantıya göre
   güncelle (varsa fark).

## 2. Bluetooth tarafı (issue_03)

1. Telefon/PC'den Bluetooth taraması yap, `ESP32_GONIOMETER` cihazı
   görünüyor mu kontrol et.
2. Bir SPP terminal uygulamasıyla (örn. "Serial Bluetooth Terminal") eşleş.
3. `S` gönder -> cihazın 50 Hz'de 28 byte'lık paketler göndermeye
   başladığını doğrula (paket formatı `include/telemetry_packet.h`'de).
4. `P` gönder -> akışın durduğunu doğrula.
5. `Z` gönder -> bir sonraki paketlerde açı değerinin sıfıra yakın
   başladığını doğrula.
6. 5 dakikalık sürekli akış testinde paket kaybı olup olmadığını say
   (`seq_num` alanındaki artışı takip ederek atlanan paket var mı bak).

## 3. Açı hesaplama kalibrasyonu (issue_04)

1. Kalibre edilmiş bir goniometre ile 0°, 30°, 60°, 90°, 120° referans
   açılarında ölçüm al, cihazın okuduğu açıyla karşılaştır.
2. Ortalama hata 2°'den büyükse `include/telemetry_packet.h` içindeki
   `DEG_PER_COUNT` sabitini (mekanik aktarım oranı varsa) güncellemek
   gerekebilir - bu durumda neden değiştirdiğini kısa bir İngilizce yorumla
   kod içine not düş.

## 4. Bitirme kriterleri (Module 1 "Done" sayılması için)

- [ ] Yukarıdaki 3 bölümdeki tüm bench testleri geçti
- [ ] `README.md` TODO Checklist'teki bench maddeleri işaretlendi
- [ ] `docs/issues/issue_01..04.md` dosyalarındaki kabul kriterleri karşılandı
  (bu issue'lar GitHub Issues'a da yüklenmişse, oradaki checkbox'ları da
  işaretleyip issue'ları kapatın)

---

## 5. GitHub'a Push Etme

Proje kökünde zaten `CONTRIBUTING.md` branch/commit kurallarını tanımlıyor,
burada sadece Module 1'e özel somut komutlar var.

```bash
# 1. main'den güncel kodu çek
git checkout main
git pull origin main

# 2. Module 1 için yeni bir feature branch aç
git checkout -b feature/m1/pcnt-bluetooth-draft

# 3. Değişiklikleri kontrol et
git status
git diff

# 4. İlgili dosyaları ekle (module1 klasörü ile sınırlı tutmaya çalışın)
git add module1_hardware_encoder/

# 5. Commit - CONTRIBUTING.md'deki [M1] etiketini kullan
git commit -m "[M1] Draft PCNT quadrature decoding, CRC-16 and BT SPP state machine"

# 6. Branch'i GitHub'a gönder
git push -u origin feature/m1/pcnt-bluetooth-draft
```

Önemli (proje kuralı, `CONTRIBUTING.md` §5): Commit mesajlarına "Co-Authored-By"
ya da benzeri bir AI atıf satırı EKLEMEYİN. Commit'i siz (takım üyesi olarak)
imzalamış gibi bırakın.

Push sonrası GitHub'da (veya `gh pr create` ile) bir Pull Request açıp ilgili
issue'yu (`#1`, `#2`, `#3`, `#4` - module-1 etiketli olanlar) referans verin,
örn. PR açıklamasına `Closes #1` yazarak.

```bash
gh pr create --title "[M1] PCNT + Bluetooth SPP draft implementation" \
  --body "Closes #1, #2 (partially), #3, #4 (partially). Needs bench validation - see module1_hardware_encoder/docs/NEXT_STEPS.md" \
  --base main
```

## 6. Arkadaşınızın Değişiklikleri Çekmesi (Pull)

Arkadaşınız kendi bilgisayarında şunları çalıştırmalı:

```bash
# Depoyu daha önce clonelamadıysa:
git clone https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer.git
cd CSE396-Group11-Knee-Goniometer

# Daha önce clonelamışsa, güncel branch listesini çeksin:
git fetch origin

# Sizin açtığınız branch'e geçsin:
git checkout feature/m1/pcnt-bluetooth-draft

# (Eğer branch zaten lokalde varsa ve güncellemek istiyorsa)
git pull origin feature/m1/pcnt-bluetooth-draft
```

PR merge olduktan sonra herkes şunu yapmalı:

```bash
git checkout main
git pull origin main
```

Ardından PlatformIO kurulu bir ortamda `cd module1_hardware_encoder && pio run`
ile derlemeyi doğrulasın.
