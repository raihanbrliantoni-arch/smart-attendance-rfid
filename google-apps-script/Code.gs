/**
 * Google Apps Script — endpoint absensi.
 *
 * Cara pakai:
 * 1. Buat Google Spreadsheet baru.
 * 2. Extension > Apps Script, tempel file ini.
 * 3. Deploy > New deployment > Web app.
 *    - Execute as: Me
 *    - Who has access: Anyone
 * 4. Salin URL /exec ke secrets.h (GAS_URL).
 *
 * Sheet "Absensi" akan dibuat otomatis pada request pertama.
 */

const SHEET_NAME = 'Absensi';

const HEADERS = [
  'Timestamp',
  'No Absen',
  'UID',
  'NIS',
  'Nama',
  'Kelas',
  'Jurusan',
  'Tanggal',
  'Waktu',
  'Status',
];

function doGet(e) {
  const params = e.parameter || {};

  const required = ['uid', 'nis', 'nama'];
  const missing = required.filter((key) => !params[key]);
  if (missing.length > 0) {
    return ContentService
      .createTextOutput('Missing parameter: ' + missing.join(', '))
      .setMimeType(ContentService.MimeType.TEXT);
  }

  const sheet = getOrCreateSheet();

  sheet.appendRow([
    new Date(),
    params.no_absen || '',
    params.uid || '',
    params.nis || '',
    params.nama || '',
    params.kelas || '',
    params.jurusan || '',
    params.tanggal || '',
    params.waktu || '',
    params.status || '',
  ]);

  return ContentService
    .createTextOutput('OK')
    .setMimeType(ContentService.MimeType.TEXT);
}

function getOrCreateSheet() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  let sheet = ss.getSheetByName(SHEET_NAME);

  if (!sheet) {
    sheet = ss.insertSheet(SHEET_NAME);
    sheet.appendRow(HEADERS);
    sheet.setFrozenRows(1);
  }

  return sheet;
}
