/*
  Universal Smart Access Control System - ESP8266 NodeMCU
  Standalone: Wi-Fi AP + local web dashboard + IR keypad + Servo/Solenoid lock.
  Core: ESP8266 Arduino core 3.x   Board: NodeMCU 1.0 (ESP-12E Module)

  NOT validated for high-security commercial use. See README.md.
*/
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <EEPROM.h>
#include <Wire.h>
#include <Servo.h>
#include <LiquidCrystal_I2C.h>
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <bearssl/bearssl_hash.h>
#include "types.h"
#include "index_html.h"

// ======================= PIN MAP (NodeMCU label -> GPIO) =======================
#define PIN_IR     14   // D5  IR receiver OUT
#define PIN_SERVO  12   // D6  servo signal
#define PIN_SOL    13   // D7  solenoid MOSFET gate (10k pulldown to GND)
#define PIN_BUZ    16   // D0  buzzer via NPN transistor
#define PIN_SDA     4   // D2  LCD I2C SDA
#define PIN_SCL     5   // D1  LCD I2C SCL
#define PIN_RESET   0   // D3  FLASH button: hold 8 s while running = factory reset

#define CFG_MAGIC      0x5AC30002UL
#define SESSION_MS     300000UL   // 5 min idle session timeout
#define LOG_SIZE       32
#define COOLDOWN_MS    2000UL     // anti repeated-unlock window after relock
#define IR_MAX_FAILS   5
#define IR_LOCKOUT_MS  30000UL
#define WEB_MAX_FAILS  5
#define WEB_LOCKOUT_MS 60000UL

// ======================= GLOBALS =======================
Config cfg;
Otp otp;
ESP8266WebServer server(80);
DNSServer dns;
IPAddress apIP(192, 168, 4, 1);
IRrecv irrecv(PIN_IR);
decode_results irRes;
Servo sv;
LiquidCrystal_I2C* lcd = nullptr;
char jb[2600];                       // shared JSON buffer (single threaded)

// ---- events / log ----
enum : uint8_t {
  EV_BOOT, EV_OK_PW, EV_OK_OTP, EV_DENIED, EV_OTP_GEN, EV_OTP_EXP, EV_OTP_REV,
  EV_PW_CHG, EV_MPW_CHG, EV_IR_CFG, EV_OPEN, EV_CLOSE, EV_LOGIN, EV_LOGIN_FAIL,
  EV_LOCKOUT, EV_SETTINGS, EV_RECOVER, EV_WIFI, EV_FACTORY
};
const char* const EVN[] = {
  "System boot", "Access granted (password)", "Access granted (OTP)", "Access denied",
  "OTP generated", "OTP expired", "OTP revoked", "Access password changed",
  "Master password changed", "Remote configuration updated", "Lock opened", "Lock closed",
  "Admin login", "Admin login failed", "Lockout (too many failures)", "Settings saved",
  "Config corrupted - reset", "Wi-Fi settings changed", "Factory reset"
};
const char* const KEYN[13] = {"0","1","2","3","4","5","6","7","8","9","Enter","Clear","Cancel"};
LogE logs[LOG_SIZE];
uint8_t logHead = 0, logCnt = 0;
uint8_t lastAcc = 0; uint32_t lastAccT = 0; bool hasLast = false;

// ---- buzzer ----
const uint16_t PT_OK[] = {90};
const uint16_t PT_KEY[] = {20};
const uint16_t PT_ERR[] = {150, 100, 150, 100, 150};
const uint16_t PT_GEN[] = {70, 70, 70};
const uint16_t PT_OPEN[] = {60};
const uint16_t PT_CLOSE[] = {60, 60, 60};
const uint16_t PT_WARN[] = {300, 150, 300};
const uint16_t PT_SYS[] = {600, 200, 100, 100, 600};
const Pat P_OK = {PT_OK, 1}, P_KEY = {PT_KEY, 1}, P_ERR = {PT_ERR, 5}, P_GEN = {PT_GEN, 3};
const Pat P_OPEN = {PT_OPEN, 1}, P_CLOSE = {PT_CLOSE, 3}, P_WARN = {PT_WARN, 3}, P_SYS = {PT_SYS, 5};
const Pat* bp = nullptr; uint8_t bi = 0; uint32_t bnext = 0;

// ---- LCD ----
char lc[2][17];
char m1[17], m2[17];
uint32_t msgUntil = 0;
bool lcdDirty = true;

// ---- lock ----
bool isOpen = false;
uint32_t openAt = 0, cooldownUntil = 0;

// ---- IR ----
int8_t learnIdx = -1;
bool testMode = false; uint32_t testUntil = 0;
uint32_t lastCode = 0, lastCodeT = 0, lastAcceptMs = 0; bool hasCode = false;
char ent[9]; uint8_t entLen = 0; uint32_t entAt = 0;
uint8_t irFails = 0; uint32_t irLockUntil = 0;

// ---- web session ----
char tok[33]; bool sess = false; uint32_t sessAt = 0;
uint8_t webFails = 0; uint32_t webLockUntil = 0;
uint32_t restartAt = 0;
bool cfgRecovered = false;

// ======================= UTIL =======================
uint32_t crc32(const uint8_t* d, size_t n) {
  uint32_t c = 0xFFFFFFFF;
  while (n--) { c ^= *d++; for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320UL & (-(int32_t)(c & 1))); }
  return ~c;
}
void rnd(uint8_t* o, size_t n) { for (size_t i = 0; i < n; i++) o[i] = RANDOM_REG32 & 0xFF; }
bool ctEq(const uint8_t* a, const uint8_t* b, size_t n) { uint8_t d = 0; for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i]; return d == 0; }
void hashPw(const uint8_t* salt, const char* pw, uint8_t* out) {
  br_sha256_context c; br_sha256_init(&c);
  br_sha256_update(&c, salt, 8); br_sha256_update(&c, pw, strlen(pw));
  br_sha256_out(&c, out);
}
bool timeUp(uint32_t t) { return (int32_t)(millis() - t) >= 0; }

void logEv(uint8_t e) {
  logs[logHead].t = millis() / 1000; logs[logHead].e = e;
  logHead = (logHead + 1) % LOG_SIZE; if (logCnt < LOG_SIZE) logCnt++;
  if (e == EV_OK_PW || e == EV_OK_OTP || e == EV_DENIED) { lastAcc = e; lastAccT = millis() / 1000; hasLast = true; }
}

// ======================= BUZZER =======================
void buzz(const Pat& p) { bp = &p; bi = 0; digitalWrite(PIN_BUZ, HIGH); bnext = millis() + p.d[0]; }
void buzzTick() {
  if (!bp || !timeUp(bnext)) return;
  bi++;
  if (bi >= bp->n) { digitalWrite(PIN_BUZ, LOW); bp = nullptr; return; }
  digitalWrite(PIN_BUZ, (bi & 1) ? LOW : HIGH);
  bnext = millis() + bp->d[bi];
}

// ======================= CONFIG STORAGE =======================
void cfgSave() { cfg.crc = crc32((uint8_t*)&cfg, sizeof(cfg) - 4); EEPROM.put(0, cfg); EEPROM.commit(); }
void cfgDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = CFG_MAGIC; cfg.configured = 0; cfg.passLen = 6; cfg.lockType = 0;
  cfg.servoLocked = 0; cfg.servoUnlocked = 90; cfg.autoRelock = 1;
  cfg.otpLen = 6; cfg.otpMax = 1; cfg.unlockSec = 30; cfg.solSec = 5; cfg.otpValidSec = 3600;
  snprintf(cfg.ssid, sizeof(cfg.ssid), "SmartAccess-%06X", ESP.getChipId());
  strlcpy(cfg.wpass, "SmartAccess", sizeof(cfg.wpass));
  rnd(cfg.accSalt, 8); hashPw(cfg.accSalt, "123456", cfg.accHash);   // default access pw, must be changed in setup
  rnd(cfg.masterSalt, 8);
}
bool cfgLoad() {
  EEPROM.begin(sizeof(Config) + 8);
  EEPROM.get(0, cfg);
  if (cfg.magic != CFG_MAGIC || cfg.crc != crc32((uint8_t*)&cfg, sizeof(cfg) - 4)) {
    cfgDefaults(); cfgSave(); return false;
  }
  return true;
}

// ======================= LCD =======================
void lcdInit() {
  uint8_t addr = 0;
  Wire.beginTransmission(0x27); if (Wire.endTransmission() == 0) addr = 0x27;
  else { Wire.beginTransmission(0x3F); if (Wire.endTransmission() == 0) addr = 0x3F; }
  if (!addr) return;                      // no LCD found: firmware still works
  lcd = new LiquidCrystal_I2C(addr, 16, 2);
  lcd->init(); lcd->backlight(); lcd->clear();
}
void lcdLine(uint8_t r, const char* s) {
  char b[17]; uint8_t i = 0;
  for (; i < 16 && s[i]; i++) b[i] = s[i];
  for (; i < 16; i++) b[i] = ' ';
  b[16] = 0;
  if (memcmp(b, lc[r], 17) == 0) return;
  memcpy(lc[r], b, 17);
  if (lcd) { lcd->setCursor(0, r); lcd->print(b); }
}
void say(const char* a, const char* b, uint16_t ms) {
  strlcpy(m1, a, 17); strlcpy(m2, b, 17); msgUntil = millis() + ms; lcdDirty = true;
}

// ======================= OTP =======================
const char* otpStatus() {
  if (!otp.exists) return "None";
  if (otp.revoked) return "Revoked";
  if (otp.uses >= otp.maxUses) return "Used";
  if (otp.expLogged || (millis() - otp.createdMs) >= otp.validMs) return "Expired";
  return "Active";
}
void otpTick() {
  if (otp.exists && !otp.revoked && otp.uses < otp.maxUses && !otp.expLogged && (millis() - otp.createdMs) >= otp.validMs) {
    otp.expLogged = true; logEv(EV_OTP_EXP);
  }
}

// ======================= LOCK =======================
uint32_t openDurMs() { return (uint32_t)(cfg.lockType ? cfg.solSec : cfg.unlockSec) * 1000UL; }
bool autoRelockOn() { return cfg.lockType == 1 || cfg.autoRelock; }   // solenoid coil never stays on
void driveLock(bool open) {
  if (cfg.lockType == 0) {
    digitalWrite(PIN_SOL, LOW);
    if (!sv.attached()) sv.attach(PIN_SERVO, 500, 2400);
    sv.write(open ? cfg.servoUnlocked : cfg.servoLocked);
  } else {
    if (sv.attached()) { sv.write(cfg.servoLocked); }   // park servo at locked angle, selected mech = solenoid
    digitalWrite(PIN_SOL, open ? HIGH : LOW);
  }
}
bool doUnlock(bool force) {
  if (isOpen) return false;
  if (!force && !timeUp(cooldownUntil)) return false;
  driveLock(true); isOpen = true; openAt = millis(); logEv(EV_OPEN); return true;
}
void doLock() {
  if (!isOpen) return;
  driveLock(false); isOpen = false; cooldownUntil = millis() + COOLDOWN_MS; logEv(EV_CLOSE); buzz(P_CLOSE);
}
void lockTick() {
  if (isOpen && autoRelockOn() && (millis() - openAt) >= openDurMs()) doLock();
}
void grant(bool viaOtp) {
  if (viaOtp) say("OTP Accepted", "Access Granted", 1200); else say("Access Granted", "Unlocking...", 1200);
  buzz(P_OK);
  doUnlock(false);
}

// ======================= IR =======================
int8_t findKey(uint32_t c) { if (!c) return -1; for (int i = 0; i < 13; i++) if (cfg.irCodes[i] == c) return i; return -1; }
bool lockedOut() { return !timeUp(irLockUntil); }
void clearEnt() { entLen = 0; ent[0] = 0; }
void denyIr() {
  clearEnt(); logEv(EV_DENIED); say("Access Denied", "Invalid Password", 2000); buzz(P_ERR);
  if (++irFails >= IR_MAX_FAILS) { irFails = 0; irLockUntil = millis() + IR_LOCKOUT_MS; logEv(EV_LOCKOUT); }
}
void submitEntry() {
  if (!entLen) return;
  uint8_t h[32];
  if (entLen == cfg.passLen) {
    hashPw(cfg.accSalt, ent, h);
    if (ctEq(h, cfg.accHash, 32)) { clearEnt(); irFails = 0; logEv(EV_OK_PW); grant(false); return; }
  }
  if (otp.exists && entLen == otp.len) {
    hashPw(otp.salt, ent, h);
    if (ctEq(h, otp.hash, 32)) {
      otpTick();
      const char* st = otpStatus();
      clearEnt();
      if (!strcmp(st, "Active")) { otp.uses++; irFails = 0; logEv(EV_OK_OTP); grant(true); return; }
      logEv(EV_DENIED);
      if (!strcmp(st, "Expired")) say("OTP Expired", "Generate New OTP", 2500); else say("OTP Invalid", st, 2000);
      buzz(P_WARN); return;
    }
  }
  denyIr();
}
void irTick() {
  if (testMode && timeUp(testUntil)) testMode = false;
  if (entLen && millis() - entAt > 15000) clearEnt();
  if (!irrecv.decode(&irRes)) return;
  uint32_t code = (uint32_t)irRes.value; bool rep = irRes.repeat; bool ovf = irRes.overflow;
  irrecv.resume();
  if (ovf || rep || code == 0 || code == 0xFFFFFFFFUL) return;
  if (code == lastCode && millis() - lastAcceptMs < 300) return;
  lastCode = code; lastAcceptMs = millis(); lastCodeT = millis(); hasCode = true;

  if (learnIdx >= 0) {
    int8_t f = findKey(code);
    if (f >= 0 && f != learnIdx) { say("Key Already Used", "Press Other Key", 1500); buzz(P_WARN); return; }
    cfg.irCodes[learnIdx] = code; cfgSave(); logEv(EV_IR_CFG);
    learnIdx = -1; say("Settings Saved", "Successfully", 1500); buzz(P_OK); return;
  }
  if (testMode) return;
  int8_t k = findKey(code);
  if (k < 0) return;
  if (lockedOut()) { buzz(P_ERR); return; }
  entAt = millis(); lcdDirty = true;
  if (k <= 9) { if (entLen < 8) { ent[entLen++] = '0' + k; ent[entLen] = 0; } buzz(P_KEY); }
  else if (k == 10) submitEntry();
  else if (k == 11) { if (entLen) ent[--entLen] = 0; buzz(P_KEY); }
  else { clearEnt(); buzz(P_KEY); }
}

// ======================= LCD RENDER =======================
void lcdTick() {
  static uint32_t last = 0;
  if (!lcdDirty && millis() - last < 250) return;
  last = millis(); lcdDirty = false;
  char a[17], b[17]; uint32_t now = millis(); a[0] = b[0] = 0;
  if ((int32_t)(msgUntil - now) > 0) { strlcpy(a, m1, 17); strlcpy(b, m2, 17); }
  else if (learnIdx >= 0) { strcpy(a, "IR Learning Mode"); strcpy(b, "Press Remote Key"); }
  else if (testMode) { strcpy(a, "IR Test Mode"); strcpy(b, "Press Remote Key"); }
  else if (entLen) { strcpy(a, "Enter Password"); memset(b, '*', entLen); b[entLen] = 0; }
  else if (isOpen) {
    strcpy(a, "DOOR UNLOCKED");
    uint32_t el = now - openAt, d = openDurMs();
    if (autoRelockOn()) snprintf(b, 17, "Relock in: %lus", (unsigned long)(((el < d ? d - el : 0) + 999) / 1000));
    else strcpy(b, "Manual lock");
  }
  else if (lockedOut()) { strcpy(a, "Locked Out"); snprintf(b, 17, "Wait %lus", (unsigned long)((irLockUntil - now + 999) / 1000)); }
  else if (!cfg.configured) { strcpy(a, "Setup Required"); strcpy(b, "192.168.4.1"); }
  else {
    switch ((now / 3000) % 3) {
      case 0: strcpy(a, "Enter Password"); strcpy(b, "Using IR Remote"); break;
      case 1: strcpy(a, "WiFi AP Ready"); strcpy(b, "192.168.4.1"); break;
      default:
        if (!strcmp(otpStatus(), "Active")) {
          strcpy(a, "OTP Active");
          snprintf(b, 17, "Valid %lum", (unsigned long)(((otp.validMs - (now - otp.createdMs)) / 1000 + 59) / 60));
        } else { strcpy(a, "SMART ACCESS"); strcpy(b, "Locked"); }
    }
  }
  lcdLine(0, a); lcdLine(1, b);
}

// ======================= WEB HELPERS =======================
void sendJ(const char* s, int code) { server.sendHeader("Cache-Control", "no-store"); server.send(code, "application/json", s); }
void sendErr(const char* m, int code) { snprintf(jb, sizeof(jb), "{\"ok\":false,\"err\":\"%s\"}", m); sendJ(jb, code); }
void sendOk() { sendJ("{\"ok\":true}", 200); }

bool authed() {
  if (!sess) return false;
  if (millis() - sessAt > SESSION_MS) { sess = false; return false; }
  const String& t = server.header("X-Token");
  if (t.length() != 32 || !ctEq((const uint8_t*)t.c_str(), (const uint8_t*)tok, 32)) return false;
  sessAt = millis(); return true;
}
bool needAuth() {
  if (authed()) return true;
  server.send(401, "application/json", "{\"ok\":false,\"err\":\"auth\"}");
  return false;
}
void newSession() {
  uint8_t r[16]; rnd(r, 16);
  for (int i = 0; i < 16; i++) { tok[i * 2] = "0123456789abcdef"[r[i] >> 4]; tok[i * 2 + 1] = "0123456789abcdef"[r[i] & 15]; }
  tok[32] = 0; sess = true; sessAt = millis();
}
bool webLocked() { return !timeUp(webLockUntil); }
void webFail() {
  logEv(EV_LOGIN_FAIL); buzz(P_ERR);
  if (++webFails >= WEB_MAX_FAILS) { webFails = 0; webLockUntil = millis() + WEB_LOCKOUT_MS; logEv(EV_LOCKOUT); }
}
bool checkMaster(const char* pw) {
  if (!cfg.configured) return false;
  uint8_t h[32]; hashPw(cfg.masterSalt, pw, h);
  return ctEq(h, cfg.masterHash, 32);
}
// Fresh master-password check for sensitive operations (on top of the session)
bool needMaster() {
  if (webLocked()) { sendErr("Too many attempts. Wait 60s", 429); return false; }
  const String& p = server.arg("mpw");
  if (!checkMaster(p.c_str())) { webFail(); sendErr("Wrong master password", 200); return false; }
  webFails = 0; return true;
}
bool argInt(const char* n, long lo, long hi, long& out, bool& bad) {
  if (!server.hasArg(n)) return false;
  String s = server.arg(n); char* e; long v = strtol(s.c_str(), &e, 10);
  if (s.length() == 0 || *e || v < lo || v > hi) { bad = true; return false; }
  out = v; return true;
}
bool validDigits(const char* s, int lo, int hi) {
  int n = strlen(s); if (n < lo || n > hi) return false;
  for (int i = 0; i < n; i++) if (s[i] < '0' || s[i] > '9') return false;
  return true;
}
bool validText(const char* s, int lo, int hi, bool noQuote) {
  int n = strlen(s); if (n < lo || n > hi) return false;
  for (int i = 0; i < n; i++) {
    if (s[i] < 32 || s[i] > 126) return false;
    if (noQuote && (s[i] == '"' || s[i] == '\\')) return false;
  }
  return true;
}
void setAccessPw(const char* pw) {
  rnd(cfg.accSalt, 8); hashPw(cfg.accSalt, pw, cfg.accHash); cfg.passLen = strlen(pw);
}
void setMasterPw(const char* pw) { rnd(cfg.masterSalt, 8); hashPw(cfg.masterSalt, pw, cfg.masterHash); }

// ======================= WEB HANDLERS =======================
void hIndex() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Frame-Options", "DENY");
  server.send_P(200, "text/html", INDEX_HTML);
}
void hState() {
  snprintf(jb, sizeof(jb), "{\"configured\":%s,\"auth\":%s}", cfg.configured ? "true" : "false", authed() ? "true" : "false");
  sendJ(jb, 200);
}
void hSetup() {
  if (cfg.configured) { sendErr("Already configured", 200); return; }
  String m = server.arg("mpw"), a = server.arg("apw");
  if (!validText(m.c_str(), 8, 32, false)) { sendErr("Master password: 8-32 characters", 200); return; }
  if (!validDigits(a.c_str(), 4, 8)) { sendErr("Access password: 4-8 digits (IR remote has digits only)", 200); return; }
  if (a == "123456") { sendErr("Choose a different access password than the default", 200); return; }
  if (m == a) { sendErr("Master and access password must differ", 200); return; }
  setMasterPw(m.c_str()); setAccessPw(a.c_str()); cfg.configured = 1; cfgSave();
  logEv(EV_PW_CHG); newSession();
  say("Password Updated", "Successfully Saved", 2000); buzz(P_OK);
  snprintf(jb, sizeof(jb), "{\"ok\":true,\"token\":\"%s\"}", tok); sendJ(jb, 200);
}
void hLogin() {
  if (!cfg.configured) { sendErr("Setup required", 200); return; }
  if (webLocked()) { sendErr("Too many attempts. Wait 60s", 429); return; }
  String m = server.arg("mpw");
  if (!checkMaster(m.c_str())) { webFail(); sendErr("Wrong master password", 200); return; }
  webFails = 0; logEv(EV_LOGIN); newSession();
  snprintf(jb, sizeof(jb), "{\"ok\":true,\"token\":\"%s\"}", tok); sendJ(jb, 200);
}
void hLogout() { if (!needAuth()) return; sess = false; sendOk(); }

void hStatus() {
  if (!needAuth()) return;
  uint32_t now = millis();
  otpTick();
  const char* os = otpStatus();
  long orem = 0; if (!strcmp(os, "Active")) orem = (long)((otp.validMs - (now - otp.createdMs)) / 1000);
  long rem = 0;
  if (isOpen) { uint32_t el = now - openAt, d = openDurMs(); rem = autoRelockOn() ? (long)((el < d ? d - el : 0) / 1000) : -1; }
  char irs[14]; if (hasCode) snprintf(irs, sizeof(irs), "0x%lX", (unsigned long)lastCode); else irs[0] = 0;
  int8_t k = findKey(lastCode);
  const char* fn = !hasCode ? "none" : (k < 0 ? "unmapped" : KEYN[k]);
  snprintf(jb, sizeof(jb),
    "{\"ok\":true,\"up\":%lu,\"heap\":%u,\"ssid\":\"%s\",\"ip\":\"192.168.4.1\",\"clients\":%u,"
    "\"lock\":\"%s\",\"type\":%u,\"rem\":%ld,\"otp\":\"%s\",\"otpRem\":%ld,\"otpAge\":%lu,"
    "\"otpUses\":%u,\"otpMax\":%u,\"otpValid\":%lu,\"last\":\"%s\",\"lastAge\":%lu,"
    "\"irLast\":\"%s\",\"irLastAge\":%lu,\"irFn\":\"%s\",\"learn\":%d,\"test\":%u}",
    (unsigned long)(now / 1000), ESP.getFreeHeap(), cfg.ssid, WiFi.softAPgetStationNum(),
    isOpen ? "UNLOCKED" : "LOCKED", cfg.lockType, rem, os, orem,
    (unsigned long)(otp.exists ? (now - otp.createdMs) / 1000 : 0), otp.uses, otp.maxUses,
    (unsigned long)(otp.validMs / 1000), hasLast ? EVN[lastAcc] : "",
    (unsigned long)(hasLast ? now / 1000 - lastAccT : 0), irs,
    (unsigned long)(hasCode ? (now - lastCodeT) / 1000 : 0), fn, learnIdx, testMode ? 1 : 0);
  sendJ(jb, 200);
}
void hCfgGet() {
  if (!needAuth()) return;
  int n = snprintf(jb, sizeof(jb),
    "{\"ok\":true,\"lockType\":%u,\"servoLocked\":%u,\"servoUnlocked\":%u,\"autoRelock\":%u,"
    "\"unlockSec\":%u,\"solSec\":%u,\"otpLen\":%u,\"otpValidSec\":%lu,\"otpMax\":%u,\"passLen\":%u,\"ssid\":\"%s\",\"codes\":[",
    cfg.lockType, cfg.servoLocked, cfg.servoUnlocked, cfg.autoRelock, cfg.unlockSec, cfg.solSec,
    cfg.otpLen, (unsigned long)cfg.otpValidSec, cfg.otpMax, cfg.passLen, cfg.ssid);
  for (int i = 0; i < 13; i++) {
    if (cfg.irCodes[i]) n += snprintf(jb + n, sizeof(jb) - n, "%s\"0x%lX\"", i ? "," : "", (unsigned long)cfg.irCodes[i]);
    else n += snprintf(jb + n, sizeof(jb) - n, "%s\"\"", i ? "," : "");
  }
  snprintf(jb + n, sizeof(jb) - n, "]}");
  sendJ(jb, 200);
}
void hCfgPost() {
  if (!needAuth()) return;
  bool bad = false; long v; Config n = cfg;
  if (argInt("lockType", 0, 1, v, bad)) n.lockType = v;
  if (argInt("servoLocked", 0, 180, v, bad)) n.servoLocked = v;
  if (argInt("servoUnlocked", 0, 180, v, bad)) n.servoUnlocked = v;
  if (argInt("autoRelock", 0, 1, v, bad)) n.autoRelock = v;
  if (argInt("unlockSec", 1, 3600, v, bad)) n.unlockSec = v;
  if (argInt("solSec", 1, 60, v, bad)) n.solSec = v;
  if (argInt("otpLen", 4, 8, v, bad)) n.otpLen = v;
  if (argInt("otpValidSec", 30, 86400, v, bad)) n.otpValidSec = v;
  if (argInt("otpMax", 1, 10, v, bad)) n.otpMax = v;
  if (bad) { sendErr("Value out of range", 200); return; }
  int d = (int)n.servoLocked - (int)n.servoUnlocked; if (d < 0) d = -d;
  if (d < 10) { sendErr("Servo angles must differ by 10+ degrees", 200); return; }
  bool mech = n.lockType != cfg.lockType || n.servoLocked != cfg.servoLocked || n.servoUnlocked != cfg.servoUnlocked;
  if (mech && isOpen) doLock();      // go to secure state with the OLD mechanism first
  cfg = n; cfgSave(); logEv(EV_SETTINGS);
  if (mech) driveLock(false);        // apply new mechanism's locked/safe state
  say("Settings Saved", "Successfully", 1500); buzz(P_OK);
  sendOk();
}
void hPassAccess() {
  if (!needAuth() || !needMaster()) return;
  String a = server.arg("apw");
  if (!validDigits(a.c_str(), 4, 8)) { sendErr("Access password: 4-8 digits", 200); return; }
  if (a == "123456") { sendErr("Default password not allowed", 200); return; }
  if (checkMaster(a.c_str())) { sendErr("Must differ from master password", 200); return; }
  setAccessPw(a.c_str()); cfgSave(); logEv(EV_PW_CHG);
  say("Password Updated", "Successfully Saved", 2000); buzz(P_OK);
  sendOk();
}
void hPassMaster() {
  if (!needAuth() || !needMaster()) return;
  String n = server.arg("npw");
  if (!validText(n.c_str(), 8, 32, false)) { sendErr("New master password: 8-32 characters", 200); return; }
  setMasterPw(n.c_str()); cfgSave(); logEv(EV_MPW_CHG); sess = false;   // force re-login
  say("Password Updated", "Successfully Saved", 2000); buzz(P_OK);
  sendOk();
}
void hWifi() {
  if (!needAuth() || !needMaster()) return;
  String s = server.arg("ssid"), p = server.arg("wpass");
  if (!validText(s.c_str(), 1, 32, true)) { sendErr("SSID: 1-32 printable chars, no quotes", 200); return; }
  if (p.length() && !validText(p.c_str(), 8, 32, false)) { sendErr("Wi-Fi password: empty (open) or 8-32 chars", 200); return; }
  strlcpy(cfg.ssid, s.c_str(), sizeof(cfg.ssid)); strlcpy(cfg.wpass, p.c_str(), sizeof(cfg.wpass));
  cfgSave(); logEv(EV_WIFI);
  sendOk();
}
void hOtpGen() {
  if (!needAuth()) return;
  char code[9];
  for (uint8_t i = 0; i < cfg.otpLen; i++) code[i] = '0' + (RANDOM_REG32 % 10);
  code[cfg.otpLen] = 0;
  memset(&otp, 0, sizeof(otp));
  rnd(otp.salt, 8); hashPw(otp.salt, code, otp.hash);
  otp.len = cfg.otpLen; otp.createdMs = millis(); otp.validMs = cfg.otpValidSec * 1000UL;
  otp.maxUses = cfg.otpMax; otp.exists = true;
  logEv(EV_OTP_GEN); say("OTP Generated", "See Dashboard", 2000); buzz(P_GEN);
  snprintf(jb, sizeof(jb), "{\"ok\":true,\"otp\":\"%s\"}", code);
  sendJ(jb, 200);
  memset(code, 0, sizeof(code)); memset(jb, 0, 32);
}
void hOtpRevoke() {
  if (!needAuth()) return;
  if (strcmp(otpStatus(), "Active")) { sendErr("No active OTP", 200); return; }
  otp.revoked = true; logEv(EV_OTP_REV); buzz(P_WARN); sendOk();
}
void hIrLearn() {
  if (!needAuth()) return;
  bool bad = false; long v;
  if (!argInt("k", -1, 12, v, bad)) { sendErr("Bad key", 200); return; }
  learnIdx = (int8_t)v; testMode = false;
  if (learnIdx >= 0) say("IR Learning Mode", "Press Remote Key", 1000);
  lcdDirty = true; sendOk();
}
void hIrTest() {
  if (!needAuth()) return;
  testMode = server.arg("on") == "1"; if (testMode) { learnIdx = -1; testUntil = millis() + 60000UL; hasCode = false; }
  lcdDirty = true; sendOk();
}
void hLock() {
  if (!needAuth()) return;
  String a = server.arg("action");
  if (a == "open" || a == "test") {
    if (isOpen) { sendErr("Already unlocked", 200); return; }
    if (!doUnlock(false)) { sendErr("Cooldown - retry in 2s", 200); return; }
    buzz(P_OPEN); say("DOOR UNLOCKED", "Web command", 1500); sendOk();
  } else if (a == "close") {
    if (!isOpen) { sendErr("Already locked", 200); return; }
    doLock(); sendOk();
  } else sendErr("Bad action", 200);
}
void hLogs() {
  if (!needAuth()) return;
  int n = snprintf(jb, sizeof(jb), "{\"ok\":true,\"up\":%lu,\"logs\":[", (unsigned long)(millis() / 1000));
  for (uint8_t i = 0; i < logCnt; i++) {
    int idx = (logHead + LOG_SIZE - 1 - i) % LOG_SIZE;
    if (n > (int)sizeof(jb) - 90) break;
    n += snprintf(jb + n, sizeof(jb) - n, "%s{\"t\":%lu,\"e\":\"%s\"}", i ? "," : "", (unsigned long)logs[idx].t, EVN[logs[idx].e]);
  }
  snprintf(jb + n, sizeof(jb) - n, "]}");
  sendJ(jb, 200);
}
void hRestart() { if (!needAuth()) return; sendOk(); restartAt = millis() + 800; }
void factoryReset() {
  logEv(EV_FACTORY); cfgDefaults(); cfgSave(); say("Factory Reset", "Restarting...", 1500); lcdDirty = true; lcdTick();
  restartAt = millis() + 1200;
}
void hReset() {
  if (!needAuth() || !needMaster()) return;
  sendOk(); factoryReset();
}
void hNotFound() {          // captive portal: send everything to the dashboard
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

// ======================= SETUP / LOOP =======================
void resetButtonTick() {
  static uint32_t since = 0;
  if (digitalRead(PIN_RESET) == LOW) {
    if (!since) since = millis();
    else if (millis() - since > 8000UL) { since = 0; factoryReset(); }
    else if (millis() - since > 2000UL) say("Hold to Reset", "Release=Cancel", 400);
  } else since = 0;
}

void setup() {
  // 1) Safe state FIRST: solenoid off, buzzer off
  pinMode(PIN_SOL, OUTPUT); digitalWrite(PIN_SOL, LOW);
  pinMode(PIN_BUZ, OUTPUT); digitalWrite(PIN_BUZ, LOW);
  pinMode(PIN_RESET, INPUT_PULLUP);
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);
  lcdInit();
  say("SMART ACCESS", "System Starting", 1500); lcdTick();

  cfgRecovered = !cfgLoad();
  driveLock(false);                          // always boot into the secured state

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(cfg.ssid, strlen(cfg.wpass) >= 8 ? cfg.wpass : nullptr, 1, 0, 4);
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", apIP);

  irrecv.enableIRIn();

  const char* hdrs[] = {"X-Token"};
  server.collectHeaders(hdrs, 1);
  server.on("/", HTTP_GET, hIndex);
  server.on("/api/state", HTTP_GET, hState);
  server.on("/api/setup", HTTP_POST, hSetup);
  server.on("/api/login", HTTP_POST, hLogin);
  server.on("/api/logout", HTTP_POST, hLogout);
  server.on("/api/status", HTTP_GET, hStatus);
  server.on("/api/cfg", HTTP_GET, hCfgGet);
  server.on("/api/cfg", HTTP_POST, hCfgPost);
  server.on("/api/pass/access", HTTP_POST, hPassAccess);
  server.on("/api/pass/master", HTTP_POST, hPassMaster);
  server.on("/api/wifi", HTTP_POST, hWifi);
  server.on("/api/otp/gen", HTTP_POST, hOtpGen);
  server.on("/api/otp/revoke", HTTP_POST, hOtpRevoke);
  server.on("/api/ir/learn", HTTP_POST, hIrLearn);
  server.on("/api/ir/test", HTTP_POST, hIrTest);
  server.on("/api/lock", HTTP_POST, hLock);
  server.on("/api/logs", HTTP_GET, hLogs);
  server.on("/api/restart", HTTP_POST, hRestart);
  server.on("/api/reset", HTTP_POST, hReset);
  server.onNotFound(hNotFound);
  server.begin();

  logEv(EV_BOOT);
  if (cfgRecovered) { logEv(EV_RECOVER); say("Config Reset", "Setup Required", 3000); buzz(P_SYS); }
  else if (!cfg.configured) say("WiFi AP Ready", "192.168.4.1", 2500);
}

void loop() {
  dns.processNextRequest();
  server.handleClient();
  irTick();
  lockTick();
  otpTick();
  buzzTick();
  resetButtonTick();
  lcdTick();
  if (restartAt && timeUp(restartAt)) { delay(50); ESP.restart(); }
  yield();
}
