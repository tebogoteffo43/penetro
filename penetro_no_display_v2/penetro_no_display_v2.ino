#include <OneWire.h>
#include <DallasTemperature.h>
#include "HX711.h"
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

// ========================
// PIN DEFINITIONS
// ========================
#define SOIL_PIN       34
#define SLIDE_PIN      35
#define ONE_WIRE_BUS   16
#define LOADCELL_DOUT  32
#define LOADCELL_SCK   33

// L298N
#define ENA  25
#define IN1  26
#define IN2  27

// ========================
// BLE UUIDs
// ========================
#define SERVICE_UUID        "12345678-1234-1234-1234-123456789abc"
#define SENSOR_CHAR_UUID    "abcd1234-ab12-ab12-ab12-abcdef123456"  // notify (existing)
#define CMD_CHAR_UUID       "abcd1234-ab12-ab12-ab12-abcdef123457"  // write  (NEW)

BLECharacteristic *pSensorChar;
BLECharacteristic *pCmdChar;
bool deviceConnected = false;

// ========================
// STATE MACHINE
// ========================
enum RodState { STATIONARY, MOVING_DOWN, STATIONARY_MEASURING, MOVING_UP };
RodState rodState = STATIONARY;

// ========================
// TIME-BASED MOVEMENT
// ========================
unsigned long moveStartTime = 0;
#define MOVE_DURATION_MS 4000   // tune this value

// ========================
// MOTOR TARGETS
// ========================
#define MOTOR_SPEED     200        // 0–255 PWM
#define TARGET_DOWN_MM  65.0       // 6.5 cm
#define TARGET_UP_MM    3.0        // "home" threshold
#define MAX_DIST_MM     100.0

// ========================
// MOTOR HELPERS
// ========================
void motorDown() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  analogWrite(ENA, MOTOR_SPEED);
}

void motorUp() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  analogWrite(ENA, MOTOR_SPEED);
}

void motorStop() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  analogWrite(ENA, 0);
}

// ========================
// BLE CALLBACKS
// ========================
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* s)    { deviceConnected = true; }
  void onDisconnect(BLEServer* s) { deviceConnected = false; s->startAdvertising(); }
};

// Called when the app writes "MOVE"
class CmdCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) {
    String val = String(pChar->getValue().c_str());
    val.trim();

    if (val == "MOVE") {

      if (rodState == STATIONARY || rodState == STATIONARY_MEASURING) {

        moveStartTime = millis();   // start timing movement

        rodState = (rodState == STATIONARY)
                   ? MOVING_DOWN
                   : MOVING_UP;
      }

      // Ignore MOVE if already moving
    }
  }
};

// ========================
// SENSORS
// ========================
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensors(&oneWire);

int readSmooth(int pin) {
  long sum = 0;

  for (int i = 0; i < 15; i++) {
    sum += analogRead(pin);
    delay(2);
  }

  return sum / 15;
}

float readPositionMM() {
  int raw = readSmooth(SLIDE_PIN);
  float pos = 1.0 - (raw / 4095.0);
  return pos * MAX_DIST_MM;
}

// ========================
// SETUP
// ========================
void setup() {

  Serial.begin(115200);
  analogSetAttenuation(ADC_11db);

  pinMode(ENA, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);

  motorStop();

  tempSensors.begin();

  // BLE
  BLEDevice::init("Penetro");

  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);

  // Sensor notify characteristic
  pSensorChar = pService->createCharacteristic(
    SENSOR_CHAR_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );

  pSensorChar->addDescriptor(new BLE2902());

  // Command write characteristic
  pCmdChar = pService->createCharacteristic(
    CMD_CHAR_UUID,
    BLECharacteristic::PROPERTY_WRITE
  );

  pCmdChar->setCallbacks(new CmdCallbacks());

  pService->start();

  BLEDevice::getAdvertising()->start();

  Serial.println("BLE ready — Advertising as Penetro");
}

// ========================
// LOOP
// ========================
void loop() {

  float distanceMM = readPositionMM();

  // ── Time-based state machine ──
  switch (rodState) {

    case MOVING_DOWN:

      motorDown();

      if (millis() - moveStartTime >= MOVE_DURATION_MS) {

        motorStop();

        rodState = STATIONARY_MEASURING;

        Serial.println(">> Done moving down");
      }

      break;

    case MOVING_UP:

      motorUp();

      if (millis() - moveStartTime >= MOVE_DURATION_MS) {

        motorStop();

        rodState = STATIONARY;

        Serial.println(">> Done moving up");
      }

      break;

    case STATIONARY:
    case STATIONARY_MEASURING:

      motorStop();

      break;
  }

  // ── Sensor readings ──
  int soilRaw = readSmooth(SOIL_PIN);

  int moisture = constrain(
    map(soilRaw, 4095, 1700, 0, 100),
    0,
    100
  );

  tempSensors.requestTemperatures();

  float tempC = tempSensors.getTempCByIndex(0);

  float weight = 0;

  // ── State string for app ──
  const char* stateStr;

  switch (rodState) {

    case STATIONARY:
      stateStr = "stationary";
      break;

    case MOVING_DOWN:
      stateStr = "moving-down";
      break;

    case STATIONARY_MEASURING:
      stateStr = "stationary-measuring";
      break;

    case MOVING_UP:
      stateStr = "moving-up";
      break;
  }

  // ── BLE notify ──
  // Format:
  // "temp,dist,moisture,weight,state"
  if (deviceConnected) {

    char buf[96];

    snprintf(
      buf,
      sizeof(buf),
      "%.1f,%.1f,%d,%.1f,%s",
      tempC,
      distanceMM,
      moisture,
      weight,
      stateStr
    );

    pSensorChar->setValue(buf);
    pSensorChar->notify();
  }

  Serial.printf(
    "Dist: %.1fmm | State: %s\n",
    distanceMM,
    stateStr
  );

  delay(300);
}