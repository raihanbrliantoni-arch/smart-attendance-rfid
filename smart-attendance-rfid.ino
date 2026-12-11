// ============================================================
//  SMART ATTENDANCE RFID — ESP32
//  Absensi siswa berbasis kartu RFID dengan LCD 20x4, buzzer,
//  log offline ke SD card, Ethernet LAN8720, Google Sheets,
//  dan dashboard Blynk.
//
//  Salin secrets.example.h menjadi secrets.h lalu isi kredensial.
//  Lihat README.md untuk wiring, library, dan cara setup.
// ============================================================

#include "secrets.h"

#include <ETH.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SPI.h>
#include <SD.h>
#include <MFRC522.h>
#include <Preferences.h>
#include <time.h>
#include <BlynkSimpleEsp32.h>

// ================= ETHERNET LAN8720 =================
#define ETH_CLK_MODE  ETH_CLOCK_GPIO0_IN
#define ETH_POWER_PIN -1
#define ETH_TYPE      ETH_PHY_LAN8720
#define ETH_ADDR      1
#define ETH_MDC_PIN   23
#define ETH_MDIO_PIN  18
bool eth_connected = false;

// ================= LCD I2C 20x4 =================
LiquidCrystal_I2C lcd(0x27, 20, 4);

// ================= RFID MFRC522 =================
#define RFID_SS   4
#define RFID_RST  15
SPIClass RFID_SPI(HSPI);
MFRC522 rfid(RFID_SS, RFID_RST);

// ================= SD CARD =================
#define SD_MISO 16
#define SD_MOSI 17
#define SD_SCK  5
#define SD_CS   12
SPIClass SDSPI(VSPI);

// ================= BUZZER =================
#define BUZZER_PIN 27

// ================= STORAGE =================
Preferences prefs;

// ================= ANTI DOUBLE TAP =================
String        lastUID = "";
unsigned long lastTap = 0;

// ================= TOTAL HADIR =================
int totalHadir = 0;

// ================= BATAS TERLAMBAT =================
// Tap setelah jam ini dianggap TERLAMBAT.
constexpr int LATE_HOUR   = 6;
constexpr int LATE_MINUTE = 30;

// ================= TIMER =================
unsigned long lastBlynkUpdate   = 0;
unsigned long lastReconnect     = 0;
unsigned long lcdReturnTime     = 0;
bool          lcdShowingResult  = false;

const unsigned long BLYNK_INTERVAL      = 2000;
const unsigned long RECONNECT_INTERVAL  = 5000;
const unsigned long LCD_RESULT_DURATION = 2000;

// ================= FREERTOS HTTP QUEUE =================
struct HttpPayload {
  int  no_absen;
  char uid[20];
  char nis[20];
  char nama[30];
  char kelas[10];
  char jurusan[20];
  char tanggal[15];
  char waktu[12];
  char status[15];
};

QueueHandle_t httpQueue;

void taskKirimHTTP(void* param)
{
  HttpPayload payload;
  for (;;)
  {
    if (xQueueReceive(httpQueue, &payload, portMAX_DELAY) == pdTRUE)
    {
      if (!eth_connected) { Serial.println("HTTP SKIP: offline"); continue; }

      WiFiClientSecure client;
      // Catatan: setInsecure() melewati validasi sertifikat.
      // Untuk produksi, ganti dengan sertifikat root Google (pinning).
      client.setInsecure();
      HTTPClient http;

      String url = String(GAS_URL)
        + "?no_absen=" + String(payload.no_absen)
        + "&uid="      + payload.uid
        + "&nis="      + payload.nis
        + "&nama="     + payload.nama
        + "&kelas="    + payload.kelas
        + "&jurusan="  + payload.jurusan
        + "&tanggal="  + payload.tanggal
        + "&waktu="    + payload.waktu
        + "&status="   + payload.status;

      http.begin(client, url);
      http.setTimeout(10000);
      int code = http.GET();
      Serial.print("HTTP GAS : "); Serial.println(code);
      http.end();
    }
  }
}

// ================= DATABASE SISWA (CONTOH) =================
// Ganti dengan data siswa yang sebenarnya.
// UID kartu dibaca dari Serial Monitor saat kartu di-tap.
struct DataSiswa {
  int    no_absen;
  String uid;
  String nis;
  String nama;
  String kelas;
  String jurusan;
};

DataSiswa siswa[] = {
  {1, "a1b2c3d4", "1001", "SISWA SATU",   "X",   "RPL 1"},
  {2, "b2c3d4e5", "1002", "SISWA DUA",    "X",   "TKJ 1"},
  {3, "c3d4e5f6", "1003", "SISWA TIGA",   "XI",  "DKV 1"},
  {4, "d4e5f6a7", "1004", "SISWA EMPAT",  "XI",  "TKJ 2"},
  {5, "e5f6a7b8", "1005", "SISWA LIMA",   "XII", "AKL 1"},
  {6, "f6a7b8c9", "1006", "SISWA ENAM",   "X",   "RPL 2"},
  {7, "a7b8c9d0", "1007", "SISWA TUJUH",  "XI",  "TRANS"},
  {8, "b8c9d0e1", "1008", "SISWA DELAPAN","XII", "DKV 2"}
};

int jumlahSiswa = sizeof(siswa) / sizeof(siswa[0]);

// ============================================================
//  ETH EVENT
// ============================================================
void WiFiEvent(WiFiEvent_t event)
{
  switch (event)
  {
    case ARDUINO_EVENT_ETH_START:
      ETH.setHostname("ESP32-ABSENSI"); break;
    case ARDUINO_EVENT_ETH_GOT_IP:
      eth_connected = true;
      Serial.print("ETH IP : "); Serial.println(ETH.localIP()); break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
    case ARDUINO_EVENT_ETH_STOP:
      eth_connected = false; break;
    default: break;
  }
}

bool internetConnected() { return eth_connected; }

// ============================================================
//  BUZZER
// ============================================================
void beepSuccess()
{
  digitalWrite(BUZZER_PIN, HIGH); delay(80);
  digitalWrite(BUZZER_PIN, LOW);  delay(80);
  digitalWrite(BUZZER_PIN, HIGH); delay(50);
  digitalWrite(BUZZER_PIN, LOW);
}

void beepError()
{
  digitalWrite(BUZZER_PIN, HIGH); delay(400);
  digitalWrite(BUZZER_PIN, LOW);
}

// ============================================================
//  SD CARD
// ============================================================
void saveSD(String data)
{
  File f = SD.open("/absensi.txt", FILE_APPEND);
  if (f) { f.println(data); f.close(); }
}

// ============================================================
//  LCD
// ============================================================
void showDefault()
{
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("ABSENSI RFID");
  lcd.setCursor(0, 1); lcd.print(internetConnected() ? "ETH ONLINE" : "OFFLINE MODE");
  lcd.setCursor(0, 2);
  if (internetConnected()) lcd.print(ETH.localIP());
  else                     lcd.print("SAVE SD CARD");
  lcd.setCursor(0, 3); lcd.print("TAP KARTU");
  lcdShowingResult = false;
}

void showResult(int no, String nama, String status, String waktu)
{
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("NO:"); lcd.print(no);
  lcd.setCursor(0, 1); lcd.print(nama);
  lcd.setCursor(0, 2); lcd.print(status);
  lcd.setCursor(0, 3); lcd.print(waktu);
  lcdShowingResult = true;
  lcdReturnTime    = millis() + LCD_RESULT_DURATION;
}

// ============================================================
//  DATE & TIME
//  getLocalTime() dipanggil sekali dengan timeout 0 agar tidak
//  blocking, lalu tanggal/waktu/status diambil dari struct tm
//  yang sama.
// ============================================================
struct WaktuAbsen {
  String tanggal;
  String waktu;
  bool   terlambat;
};

WaktuAbsen getWaktuAbsen()
{
  WaktuAbsen hasil;
  struct tm t;

  if (!getLocalTime(&t, 0))
  {
    hasil.tanggal   = "00-00-0000";
    hasil.waktu     = "00:00:00";
    hasil.terlambat = false;
    return hasil;
  }

  char buf[20];
  strftime(buf, sizeof(buf), "%d-%m-%Y", &t);
  hasil.tanggal = String(buf);

  strftime(buf, sizeof(buf), "%H:%M:%S", &t);
  hasil.waktu = String(buf);

  hasil.terlambat = (t.tm_hour > LATE_HOUR
                     || (t.tm_hour == LATE_HOUR && t.tm_min >= LATE_MINUTE));
  return hasil;
}

// ============================================================
//  PREFERENCES
// ============================================================
void loadTotalHadir()
{
  prefs.begin("hadir", true);
  totalHadir = prefs.getInt("total", 0);
  prefs.end();
}

void saveTotalHadir()
{
  prefs.begin("hadir", false);
  prefs.putInt("total", totalHadir);
  prefs.end();
}

// ============================================================
//  BLYNK RESTART
// ============================================================
BLYNK_WRITE(V3)
{
  if (param.asInt() == 1) { Blynk.virtualWrite(V3, 0); delay(300); ESP.restart(); }
}

// ============================================================
//  SETUP
// ============================================================
void setup()
{
  Serial.begin(115200);
  loadTotalHadir();

  Wire.begin(32, 33);
  lcd.init(); lcd.backlight(); lcd.clear();
  lcd.setCursor(0, 0); lcd.print("START SYSTEM");

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  RFID_SPI.begin(14, 2, 13, RFID_SS);
  rfid.PCD_Init();

  SDSPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, SDSPI))
  { lcd.setCursor(0, 1); lcd.print("SD FAIL"); }
  else
  { lcd.setCursor(0, 1); lcd.print("SD READY"); }

  WiFi.onEvent(WiFiEvent);
  ETH.begin(ETH_TYPE, ETH_ADDR, ETH_MDC_PIN, ETH_MDIO_PIN, ETH_POWER_PIN, ETH_CLK_MODE);

  Blynk.config(BLYNK_AUTH_TOKEN);

  // Sinkronisasi NTP di background; getLocalTime timeout 0 tidak blocking.
  configTime(7 * 3600, 0, "pool.ntp.org");

  // Task HTTP di Core 0 supaya loop RFID tetap responsif.
  httpQueue = xQueueCreate(5, sizeof(HttpPayload));
  xTaskCreatePinnedToCore(taskKirimHTTP, "HTTP_TASK", 8192, NULL, 1, NULL, 0);

  delay(3000);
  showDefault();
}

// ============================================================
//  LOOP
// ============================================================
void loop()
{
  // Kembalikan LCD ke tampilan default tanpa delay().
  if (lcdShowingResult && millis() >= lcdReturnTime)
    showDefault();

  // Blynk
  if (internetConnected())
  {
    if (!Blynk.connected())
    {
      if (millis() - lastReconnect >= RECONNECT_INTERVAL)
      {
        lastReconnect = millis();
        Blynk.connect(100);
      }
    }
    else
    {
      Blynk.run();
      if (millis() - lastBlynkUpdate >= BLYNK_INTERVAL)
      {
        lastBlynkUpdate = millis();
        Blynk.virtualWrite(V1, totalHadir);
        Blynk.virtualWrite(V2, "ONLINE");
      }
    }
  }

  // RFID
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial())   return;

  String uid = "";
  for (byte i = 0; i < rfid.uid.size; i++)
    uid += String(rfid.uid.uidByte[i], HEX);
  uid.toLowerCase();
  Serial.print("UID : "); Serial.println(uid);

  // Anti double tap
  if (uid == lastUID && millis() - lastTap < 3000)
  {
    rfid.PICC_HaltA(); rfid.PCD_StopCrypto1(); return;
  }
  lastUID = uid;
  lastTap = millis();

  bool ditemukan = false;

  for (int i = 0; i < jumlahSiswa; i++)
  {
    if (uid != siswa[i].uid) continue;

    ditemukan = true;
    totalHadir++;
    saveTotalHadir();

    WaktuAbsen wa     = getWaktuAbsen();
    String     status = wa.terlambat ? "TERLAMBAT" : "TEPAT_WAKTU";

    beepSuccess();
    showResult(siswa[i].no_absen, siswa[i].nama, status, wa.waktu);
    saveSD(siswa[i].nama + "," + status + "," + wa.tanggal + "," + wa.waktu);

    // Kirim ke task HTTP (tidak blocking).
    HttpPayload p;
    p.no_absen = siswa[i].no_absen;
    siswa[i].uid.toCharArray(p.uid,        sizeof(p.uid));
    siswa[i].nis.toCharArray(p.nis,        sizeof(p.nis));
    siswa[i].nama.toCharArray(p.nama,      sizeof(p.nama));
    siswa[i].kelas.toCharArray(p.kelas,    sizeof(p.kelas));
    siswa[i].jurusan.toCharArray(p.jurusan,sizeof(p.jurusan));
    wa.tanggal.toCharArray(p.tanggal,      sizeof(p.tanggal));
    wa.waktu.toCharArray(p.waktu,          sizeof(p.waktu));
    status.toCharArray(p.status,           sizeof(p.status));

    xQueueSend(httpQueue, &p, 0);

    if (internetConnected() && Blynk.connected())
    {
      Blynk.virtualWrite(V4, siswa[i].nama);
      Blynk.virtualWrite(V5, status);
    }
    break;
  }

  if (!ditemukan)
  {
    beepError();
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print("KARTU");
    lcd.setCursor(0, 1); lcd.print("TIDAK TERDAFTAR");
    lcdShowingResult = true;
    lcdReturnTime    = millis() + 1500;
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}
