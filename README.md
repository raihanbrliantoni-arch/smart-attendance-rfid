# Smart Attendance RFID — ESP32

[![Platform](https://img.shields.io/badge/platform-ESP32-informational)](https://www.espressif.com/)
[![Framework](https://img.shields.io/badge/framework-Arduino%20IDE-00979D?logo=arduino&logoColor=white)](https://www.arduino.cc/)
[![License](https://img.shields.io/badge/license-MIT-22c55e)](LICENSE)

Sistem absensi siswa berbasis kartu RFID. Setiap tap kartu akan menampilkan data siswa di LCD, membunyikan buzzer, menyimpan log ke SD card, mengirim data ke Google Sheets, dan memperbarui dashboard Blynk. Dirancang tetap bisa mencatat absensi saat jaringan putus (offline mode).

## Daftar Isi

- [Fitur](#fitur)
- [Cara Kerja](#cara-kerja)
- [Kebutuhan Hardware](#kebutuhan-hardware)
- [Wiring](#wiring)
- [Library](#library)
- [Setup](#setup)
- [Struktur Repository](#struktur-repository)
- [Keamanan](#keamanan)
- [Known Limitations](#known-limitations)
- [Troubleshooting](#troubleshooting)
- [Lisensi](#lisensi)

## Fitur

- Pembacaan kartu RFID MFRC522 dengan anti double-tap (3 detik).
- LCD I2C 20x4: status jaringan, nama siswa, status, dan jam.
- Buzzer berbeda untuk tap berhasil dan kartu tidak terdaftar.
- Log offline ke `absensi.txt` di SD card.
- Koneksi Ethernet LAN8720 (lebih stabil daripada WiFi untuk perangkat statis).
- Pengiriman data non-blocking memakai FreeRTOS queue + task di Core 0.
- Deteksi terlambat otomatis (default setelah 06:30, bisa diubah di sketch).
- Sinkronisasi waktu NTP dengan `getLocalTime()` non-blocking.
- Integrasi Google Sheets melalui Google Apps Script.
- Dashboard Blynk: total hadir, status perangkat, nama & status tap terakhir, dan tombol restart.
- Penghitung total hadir disimpan di NVS (Preferences), tetap ada setelah reboot.

## Cara Kerja

```mermaid
flowchart TD
    A([Tap kartu]) --> B{UID terdaftar?}
    B -- Tidak --> C[Buzzer error + LCD<br/>KARTU TIDAK TERDAFTAR]
    B -- Ya --> D[Buzzer sukses + LCD<br/>nama / status / jam]
    D --> E[Log ke SD card]
    D --> F[Antrian HTTP - FreeRTOS]
    F --> G[Google Sheets]
    D --> H[Dashboard Blynk]
```

1. MFRC522 membaca UID kartu.
2. UID dicocokkan dengan array `siswa[]`.
3. Jika cocok: buzzer berbunyi, LCD menampilkan nama/status/jam, log ditulis ke SD, lalu payload dimasukkan ke queue HTTP.
4. Task HTTP di Core 0 mengirim data ke Google Sheets tanpa memblokir pembacaan kartu berikutnya.
5. Jika jaringan putus, data tetap tersimpan di SD dan LCD menampilkan `OFFLINE MODE`.

## Kebutuhan Hardware

| Komponen | Keterangan |
|---|---|
| ESP32 | DevKit dengan akses ke PHY Ethernet (mis. ESP32-WROOM + modul LAN8720) |
| MFRC522 | Modul RFID 13.56 MHz + kartu/tag |
| LCD 20x4 I2C | Alamat default `0x27` |
| Modul LAN8720 | PHY Ethernet, alamat PHY `1` |
| MicroSD + modul | Untuk log offline |
| Buzzer | Aktif HIGH |
| Kabel jumper, breadboard/PCB | — |

## Wiring

![Diagram wiring](docs/pinout.svg)

### LCD I2C
| LCD | ESP32 |
|---|---|
| SDA | GPIO 21 |
| SCL | GPIO 22 |
| VCC | 3V3 / 5V sesuai modul |
| GND | GND |

### MFRC522 (SPI — HSPI)
| MFRC522 | ESP32 |
|---|---|
| SCK | GPIO 14 |
| MISO | GPIO 2 |
| MOSI | GPIO 13 |
| SS / SDA | GPIO 4 |
| RST | GPIO 15 |
| 3.3V | 3V3 |
| GND | GND |

### SD Card (SPI — VSPI)
| SD | ESP32 |
|---|---|
| SCK | GPIO 5 |
| MISO | GPIO 16 |
| MOSI | GPIO 17 |
| CS | GPIO 12 |

> **Catatan:** GPIO 12 adalah strapping pin. Jika perangkat gagal boot saat SD terpasang, lepaskan SD saat flashing/booting atau pindahkan CS ke pin lain dan sesuaikan `SD_CS`.

### Buzzer
| Buzzer | ESP32 |
|---|---|
| + | GPIO 27 |
| − | GND |

### LAN8720
| LAN8720 | ESP32 |
|---|---|
| MDC | GPIO 23 |
| MDIO | GPIO 18 |
| PHY ADDR | 1 |
| CLK | GPIO 0 (input) |
| POWER | — (tidak dipakai) |

## Library

Install melalui Arduino IDE Library Manager:

- **MFRC522** — pembaca RFID
- **LiquidCrystal_I2C** — LCD I2C
- **Blynk** — dashboard IoT

Board package: **esp32 by Espressif Systems** (Arduino IDE → Boards Manager).

Library bawaan ESP32 yang dipakai: `WiFi`, `ETH`, `HTTPClient`, `WiFiClientSecure`, `SPI`, `SD`, `Wire`, `Preferences`, `time`.

## Setup

### 1. Konfigurasi rahasia

```bash
cp secrets.example.h secrets.h
```

Isi `secrets.h`:

```c
#define BLYNK_TEMPLATE_ID   "TMPL_XXXXXXXXX"
#define BLYNK_TEMPLATE_NAME "Smart Attendance"
#define BLYNK_AUTH_TOKEN    "token-dari-blynk"

#define GAS_URL "https://script.google.com/macros/s/XXXX/exec"
```

`secrets.h` sudah masuk `.gitignore`, jadi tidak akan ikut ter-commit.

### 2. Google Sheets

1. Buat Google Spreadsheet baru.
2. Buka **Extensions → Apps Script**, tempel isi `google-apps-script/Code.gs`.
3. **Deploy → New deployment → Web app**.
   - Execute as: **Me**
   - Who has access: **Anyone**
4. Salin URL yang berakhiran `/exec` ke `GAS_URL`.
5. Sheet bernama `Absensi` akan dibuat otomatis saat request pertama.

Data yang dikirim sebagai query string:

```
?no_absen=1&uid=a1b2c3d4&nis=1001&nama=SISWA+SATU
&kelas=X&jurusan=RPL+1&tanggal=11-12-2026&waktu=06:15:02&status=TEPAT_WAKTU
```

### 3. Dashboard Blynk

Buat template dengan datastream:

| Virtual Pin | Tipe | Fungsi |
|---|---|---|
| V1 | Integer | Total hadir |
| V2 | String | Status perangkat (`ONLINE`) |
| V3 | Integer | Tombol restart (tulis `1`) |
| V4 | String | Nama siswa terakhir |
| V5 | String | Status tap terakhir |

### 4. Data siswa

Edit array `siswa[]` di sketch:

```cpp
DataSiswa siswa[] = {
  {1, "a1b2c3d4", "1001", "SISWA SATU", "X", "RPL 1"},
};
```

Untuk mendapatkan UID kartu: buka Serial Monitor (115200), tap kartu, lalu salin nilai `UID : ...`.

### 5. Upload

Buka `smart-attendance-rfid.ino` di Arduino IDE, pilih board ESP32 yang sesuai, lalu upload.

## Struktur Repository

```
smart-attendance-rfid/
├── smart-attendance-rfid.ino   # firmware utama
├── secrets.example.h           # contoh konfigurasi (salin ke secrets.h)
├── google-apps-script/
│   └── Code.gs                 # endpoint Google Sheets
├── docs/
│   └── pinout.svg              # diagram wiring
├── .editorconfig
├── .gitattributes
├── .gitignore
├── LICENSE
└── README.md
```

## Keamanan

- **Jangan commit `secrets.h`.** Token Blynk dan URL Apps Script bersifat rahasia.
- Ganti/rotate token Blynk jika pernah terekspos.
- `client.setInsecure()` dipakai agar koneksi TLS tidak gagal karena sertifikat. Untuk produksi, gunakan sertifikat root Google (certificate pinning).
- Web App Apps Script dengan akses "Anyone" bisa dipanggil siapa saja yang tahu URL. Tambahkan token rahasia pada query string jika data absensi sensitif.
- Data siswa di repo ini adalah contoh. Jangan publikasikan nama, NIS, atau UID kartu siswa asli.

## Known Limitations

- Sketch memakai transport WiFi bawaan Blynk (`BlynkSimpleEsp32`). Jika perangkat hanya memakai Ethernet LAN8720, dashboard Blynk bisa tetap offline; data absensi tetap terkirim ke Google Sheets. Untuk Blynk via Ethernet, gunakan library/transport Ethernet yang sesuai.
- `totalHadir` menghitung jumlah tap, bukan jumlah siswa unik per hari. Reset manual lewat Preferences jika diperlukan.
- NTP membutuhkan akses internet. Tanpa internet, jam akan menampilkan `00:00:00` dan log tetap tersimpan di SD.

## Troubleshooting

| Gejala | Kemungkinan penyebab | Solusi |
|---|---|---|
| LCD kosong / hanya backlight | Alamat I2C salah atau SDA/SCL tertukar | Scan alamat I2C, sesuaikan `0x27` di sketch |
| `SD FAIL` saat boot | Kartu belum FAT32 atau GPIO 12 menarik pin strapping | Format FAT32, lepas kartu saat boot, atau pindahkan `SD_CS` |
| Kartu selalu "TIDAK TERDAFTAR" | UID di array tidak sama (leading zero / huruf besar) | Cocokkan dengan output `UID : ...` di Serial Monitor |
| Jam selalu `00:00:00` | NTP belum sinkron / tidak ada internet | Cek kabel Ethernet dan status `ETH ONLINE` |
| Data tidak masuk Google Sheets | URL salah atau deployment bukan "Anyone" | Buka `GAS_URL` di browser, pastikan membalas `OK`, lalu deploy ulang |
| Ethernet tidak mendapat IP | PHY address / clock LAN8720 salah | Cek wiring MDC/MDIO dan `ETH_ADDR` |
| Blynk offline padahal internet jalan | Blynk memakai transport WiFi | Lihat [Known Limitations](#known-limitations) |

## Lisensi

[MIT](LICENSE)
