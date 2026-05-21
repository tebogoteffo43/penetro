#include <OneWire.h>

#include <DallasTemperature.h>

#include "HX711.h"

#include <Wire.h>

#include <Adafruit_INA219.h>

 

#include <Adafruit_GFX.h>

#include <Adafruit_PCD8544.h>

 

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

// NOKIA DISPLAY

// ========================

 

#define LCD_CLK   18

#define LCD_DIN   23

#define LCD_DC    19

#define LCD_CS    5

#define LCD_RST   14

 

Adafruit_PCD8544 display(

  LCD_CLK,

  LCD_DIN,

  LCD_DC,

  LCD_CS,

  LCD_RST

);

 

// ========================

// BLE UUIDs

// ========================

 

#define SERVICE_UUID     "12345678-1234-1234-1234-123456789abc"

#define SENSOR_CHAR_UUID "abcd1234-ab12-ab12-ab12-abcdef123456"

#define CMD_CHAR_UUID    "abcd1234-ab12-ab12-ab12-abcdef123457"

 

BLECharacteristic *pSensorChar;

BLECharacteristic *pCmdChar;

 

bool deviceConnected = false;

 

// ========================

// STATES

// ========================

 

enum RodState {

  STATIONARY,

  MOVING_DOWN,

  STATIONARY_MEASURING,

  MOVING_UP

};

 

RodState rodState = STATIONARY;

 

bool cmdMove = false;

 

unsigned long moveStartTime = 0;

 

#define MOVE_TIMEOUT_MS 10000

 

// ========================

// MOTOR TARGETS

// ========================

 

#define MOTOR_SPEED     220

 

#define TARGET_DOWN_MM  65.0

#define TARGET_UP_MM    3.0

 

#define MAX_DIST_MM     100.0

 

// ========================

// BATTERY

// ========================

 

Adafruit_INA219 ina219;

 

const float BAT_MAX_V = 8.4;   // 2S LiPo fully charged

const float BAT_MIN_V = 6.0;   // 2S LiPo cutoff (3.0V/cell)

const float BAT_MAH   = 8800.0;

 

// FIX: Coulomb counter starts at 0 — correctly set in setup()

// after reading a valid boot voltage.

float totalMAh = 0.0;

 

unsigned long lastBatTime = 0;

 

int batteryPct = 100;

 

bool ina219Ok = false;   // FIX: track whether INA219 init succeeded

 

// ========================

// SENSORS

// ========================

 

OneWire oneWire(ONE_WIRE_BUS);

DallasTemperature tempSensors(&oneWire);

 

HX711 scale;

 

// ========================

// MOTOR FUNCTIONS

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

 

  void onConnect(BLEServer* s) {

    deviceConnected = true;

  }

 

  void onDisconnect(BLEServer* s) {

    deviceConnected = false;

    s->startAdvertising();

  }

};

 

class CmdCallbacks : public BLECharacteristicCallbacks {

 

  void onWrite(BLECharacteristic *pChar) {

 

    String val = String(pChar->getValue().c_str());

 

    val.trim();

 

    if (val == "MOVE") {

      cmdMove = true;

    }

  }

};

 

// ========================

// HELPERS

// ========================

 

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

 

// FIX: helper to get a stable, averaged bus voltage from the INA219.

// Takes several samples with a short gap so the ADC has time to settle.

float readBusVoltageAvg(int samples = 8, int delayMs = 20) {

 

  float sum = 0.0;

 

  for (int i = 0; i < samples; i++) {

    sum += ina219.getBusVoltage_V();

    delay(delayMs);

  }

 

  return sum / samples;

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

 

  // ── INA219 init ────────────────────────────────────────────────

  // FIX: check whether the INA219 was found on the I2C bus.

  //      begin() returns false if the device doesn't ACK — previously

  //      this was silently ignored, causing all voltage reads to return 0.

  ina219Ok = ina219.begin();

 

  if (!ina219Ok) {

    Serial.println("WARNING: INA219 not found — battery % will be unavailable");

  }

 

  // FIX: Give the INA219 time to complete its first internal conversion

  //      before reading boot voltage.  Without this delay the bus-voltage

  //      register can still be 0x0000, which maps to 0 V, which triggers

  //      the chain: bootSoC = 0 % → totalMAh = 8800 mAh (fully depleted)

  //      → socAh = 0 % for the entire session.

  delay(500);

 

  if (ina219Ok) {

 

    // FIX: average several samples for a stable boot-voltage reading.

    float bootV = readBusVoltageAvg(8, 20);

 

    Serial.printf("Boot bus voltage: %.3f V\n", bootV);

 

    // FIX: if the measured voltage is outside the valid battery range

    //      (e.g. INA219 connected but shunt wired incorrectly, or a cold

    //      read glitch), default to 100 % rather than poisoning the

    //      Coulomb counter.

    if (bootV < BAT_MIN_V || bootV > (BAT_MAX_V + 0.5)) {

 

      Serial.println("WARNING: boot voltage out of range — assuming 100 % SoC");

 

      totalMAh = 0.0;   // treat as full

 

    } else {

 

      float bootSoC = constrain(

        ((bootV - BAT_MIN_V) / (BAT_MAX_V - BAT_MIN_V)) * 100.0,

        0.0,

        100.0

      );

 

      // Coulomb counter starts at equivalent consumed charge

      totalMAh = BAT_MAH * (1.0 - bootSoC / 100.0);

 

      Serial.printf("Boot SoC: %.1f %%  (totalMAh = %.0f)\n", bootSoC, totalMAh);

    }

 

  } else {

 

    // INA219 missing — start counter at 0 (optimistic; voltage path unavailable)

    totalMAh = 0.0;

  }

 

  lastBatTime = millis();

 

  // DISPLAY

 

  display.begin();

  display.setContrast(45);

 

  display.clearDisplay();

 

  display.setTextSize(1);

  display.setTextColor(BLACK);

 

  display.setCursor(0, 0);

  display.println("Penetrometer");

  display.println("Starting...");

  display.display();

 

  // BLE

 

  BLEDevice::init("Penetro");

 

  BLEServer *pServer = BLEDevice::createServer();

 

  pServer->setCallbacks(new ServerCallbacks());

 

  BLEService *pService =

    pServer->createService(SERVICE_UUID);

 

  pSensorChar = pService->createCharacteristic(

    SENSOR_CHAR_UUID,

    BLECharacteristic::PROPERTY_READ |

    BLECharacteristic::PROPERTY_NOTIFY

  );

 

  pSensorChar->addDescriptor(new BLE2902());

 

  pCmdChar = pService->createCharacteristic(

    CMD_CHAR_UUID,

    BLECharacteristic::PROPERTY_WRITE

  );

 

  pCmdChar->setCallbacks(new CmdCallbacks());

 

  pService->start();

 

  BLEDevice::getAdvertising()->start();

 

  Serial.println("System Ready");

}

 

// ========================

// LOOP

// ========================

 

void loop() {

 

  float distanceMM = readPositionMM();

 

  // ========================

  // HANDLE MOVE COMMAND

  // ========================

 

  if (cmdMove) {

 

    cmdMove = false;

 

    if (rodState == STATIONARY) {

 

      rodState = MOVING_DOWN;

      moveStartTime = millis();

 

      Serial.println("Moving Down");

    }

 

    else if (rodState == STATIONARY_MEASURING) {

 

      rodState = MOVING_UP;

      moveStartTime = millis();

 

      Serial.println("Moving Up");

    }

  }

 

  // ========================

  // STATE MACHINE

  // ========================

 

  switch (rodState) {

 

    case MOVING_DOWN:

 

      motorDown();

 

      if (distanceMM >= TARGET_DOWN_MM) {

 

        motorStop();

 

        rodState = STATIONARY_MEASURING;

 

        Serial.println("Reached Bottom");

      }

 

      else if (millis() - moveStartTime > MOVE_TIMEOUT_MS) {

 

        motorStop();

 

        rodState = STATIONARY_MEASURING;

 

        Serial.println("Timeout Bottom");

      }

 

      break;

 

    case MOVING_UP:

 

      motorUp();

 

      if (distanceMM <= TARGET_UP_MM) {

 

        motorStop();

 

        rodState = STATIONARY;

 

        Serial.println("Reached Top");

      }

 

      else if (millis() - moveStartTime > MOVE_TIMEOUT_MS) {

 

        motorStop();

 

        rodState = STATIONARY;

 

        Serial.println("Timeout Top");

      }

 

      break;

 

    case STATIONARY:

    case STATIONARY_MEASURING:

 

      motorStop();

 

      break;

  }

 

  // ========================

  // SENSOR READINGS

  // ========================

 

  int soilRaw = readSmooth(SOIL_PIN);

 

  int moisture = constrain(

    map(soilRaw, 4095, 1700, 0, 100),

    0,

    100

  );

 

  tempSensors.requestTemperatures();

 

  float tempC = tempSensors.getTempCByIndex(0);

 

  float weight = 0;

 

  // ========================

  // BATTERY

  // ========================

 

  if (ina219Ok) {

 

    float busV = ina219.getBusVoltage_V();

 

    float current_mA = ina219.getCurrent_mA();

 

    // FIX: guard against NaN *and* implausibly large/negative readings

    //      that would corrupt the Coulomb counter.

    if (isnan(current_mA) || current_mA < -500.0 || current_mA > 20000.0) {

      current_mA = 0.0;

    }

 

    unsigned long now = millis();

 

    float dt_h = (now - lastBatTime) / 3600000.0;

 

    totalMAh += current_mA * dt_h;

 

    totalMAh = constrain(totalMAh, 0.0, BAT_MAH);

 

    lastBatTime = now;

 

    // Voltage-based SoC (instantaneous)

    float socV = constrain(

      ((busV - BAT_MIN_V) / (BAT_MAX_V - BAT_MIN_V)) * 100.0,

      0.0,

      100.0

    );

 

    // Coulomb-counting SoCa
   

    float socAh = constrain(

      (1.0 - (totalMAh / BAT_MAH)) * 100.0,

      0.0,

      100.0

    );

 

    // FIX: weight voltage more heavily (0.6 vs 0.4) so a bad current

    //      reading drifts the estimate less aggressively.

    //      Original weighting (0.3 / 0.7) let a poisoned Coulomb counter

    //      dominate the displayed percentage.

    batteryPct = (int)(0.6 * socV + 0.4 * socAh);

 

    // FIX: sanity clamp — never display outside 0–100

    batteryPct = constrain(batteryPct, 0, 100);

 

  }

  // If ina219Ok == false, batteryPct stays at the last good value (100 at boot).

 

  // ========================

  // STATE STRING

  // ========================

 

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

 

  // ========================

  // DISPLAY

  // ========================

 

  display.clearDisplay();

 

  display.setCursor(0, 0);

 

  display.print("Depth:");

  display.print(distanceMM, 0);

  display.println("mm");

 

  display.print("Temp:");

  display.print(tempC, 1);

  display.println("C");

 

  display.print("Moist:");

  display.print(moisture);

  display.println("%");

 

  display.print("Batt:");

  display.print(batteryPct);

  display.println("%");

 

  display.println(stateStr);

 

  display.display();

 

  // ========================

  // BLE

  // ========================

 

  if (deviceConnected) {

 

    char buf[120];

 

    snprintf(

      buf,

      sizeof(buf),

      "%.1f,%.1f,%d,%.1f,%s,%d",

      tempC,

      distanceMM,

      moisture,

      weight,

      stateStr,

      batteryPct

    );

 

    pSensorChar->setValue(buf);

 

    pSensorChar->notify();

  }

 

  // ========================

  // SERIAL

  // ========================

 

  Serial.printf(

    "D=%.1f T=%.1f M=%d Batt=%d%% State=%s\n",

    distanceMM,

    tempC,

    moisture,

    batteryPct,

    stateStr

  );


  delay(100);

}

 
