#pragma once
#include <Arduino.h>

// Persistent configuration (stored in EEPROM emulation, CRC protected)
struct Config {
  uint32_t magic;
  uint8_t  configured;      // 0 = first-time setup still required
  uint8_t  passLen;         // length of access password (digits)
  uint8_t  lockType;        // 0 = servo, 1 = solenoid
  uint8_t  servoLocked;     // degrees
  uint8_t  servoUnlocked;   // degrees
  uint8_t  autoRelock;      // 1 = relock after unlock duration (solenoid is always auto)
  uint8_t  otpLen;          // 4..8
  uint8_t  otpMax;          // max successful uses per OTP (1 = single-use)
  uint16_t unlockSec;       // door unlock duration (servo)
  uint16_t solSec;          // solenoid activation duration (max 60)
  uint32_t otpValidSec;     // OTP validity
  char     ssid[33];
  char     wpass[33];
  uint8_t  masterSalt[8];
  uint8_t  masterHash[32];
  uint8_t  accSalt[8];
  uint8_t  accHash[32];
  uint32_t irCodes[13];     // 0-9, Enter, Clear, Cancel (0 = not mapped)
  uint32_t crc;             // MUST stay last
};

// OTP lives in RAM only (never written to flash). Only a salted hash is kept.
struct Otp {
  bool     exists;
  bool     revoked;
  bool     expLogged;
  uint8_t  len;
  uint8_t  maxUses;
  uint8_t  uses;
  uint8_t  salt[8];
  uint8_t  hash[32];
  uint32_t createdMs;
  uint32_t validMs;
};

struct LogE {
  uint32_t t;   // uptime seconds
  uint8_t  e;   // event id
};

// Buzzer pattern: alternating ON/OFF durations in ms, starting with ON
struct Pat {
  const uint16_t* d;
  uint8_t n;
};
