#pragma once

// Salin file ini menjadi secrets.h, lalu isi dengan nilai milikmu.
// secrets.h sudah masuk .gitignore sehingga tidak akan ter-commit.

// --- Blynk (https://blynk.cloud) -------------------------------------------
// Buat template + device, lalu salin nilainya dari tab Device Info.
#define BLYNK_TEMPLATE_ID   "TMPL_XXXXXXXXX"
#define BLYNK_TEMPLATE_NAME "Smart Attendance"
#define BLYNK_AUTH_TOKEN    "ISI_TOKEN_BLYNK_DI_SINI"

// --- Google Apps Script Web App --------------------------------------------
// Deploy Apps Script (lihat google-apps-script/Code.gs) sebagai Web App,
// akses "Anyone", lalu tempel URL /exec di sini.
#define GAS_URL "https://script.google.com/macros/s/ISI_DEPLOYMENT_ID/exec"
