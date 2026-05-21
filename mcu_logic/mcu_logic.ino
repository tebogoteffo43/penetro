#include <OneWire.h>
#include <DallasTemperature.h>
#include "HX711.h"

//#include <Adafruit_GFX.h>
//#include <Adafruit_PCD8544.h>

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

// ========================
// PIN DEFINITIONS
// ========================

#define SOIL_PIN 34
#define SLIDE_PIN 35
#define ONE_WIRE_BUS 16
#define LOADCELL_DOUT 32
#define LOADCELL_SCK 33

// Nokia 5110 LCD: CLK, DIN, DC, CE, RST
//Adafruit_PCD8544 display = Adafruit_PCD8544(18, 23, 19, 5, 14);

// ========================
// BLE
// ========================

#define SERVICE_UUID        "12345678-1234-1234-1234-123456789abc"
#define CHARACTERISTIC_UUID "abcd1234-ab12-ab12-ab12-abcdef123456"

BLECharacteristic *pCharacteristic;
bool deviceConnected = false;

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* s)    { deviceConnected = true; }
  void onDisconnect(BLEServer* s) { deviceConnected = false; s->startAdvertising(); }
};

// ========================
// CALIBRATION VALUES
// ========================

int dryValue = 4095;
int wetValue = 1700;

float maxDistanceMM = 100.0;

float calibration_factor = -100.0;

// ========================
// OBJECTS
// ========================

OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensors(&oneWire);

HX711 scale;

// ========================
// SMOOTHING FUNCTION
// ========================

int readSmooth(int pin) {
  long sum = 0;
  const int samples = 15;

  for (int i = 0; i < samples; i++) {
    sum += analogRead(pin);
    delay(2);
  }

  return sum / samples;
}

// ========================
// SETUP
// ========================

void setup() {
  Serial.begin(115200);
  delay(2000);

  analogSetAttenuation(ADC_11db);

  tempSensors.begin();

  scale.begin(LOADCELL_DOUT, LOADCELL_SCK);
  delay(2000);
  scale.tare();

  display.begin();
  display.setContrast(55);
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(BLACK);
  display.setCursor(0,0);
  display.println("System Ready");
  display.display();

  Serial.println("System ready");

  // BLE
  BLEDevice::init("Penetro");
  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());
  BLEService *pService = pServer->createService(SERVICE_UUID);
  pCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  pCharacteristic->addDescriptor(new BLE2902());
  pService->start();
  BLEDevice::getAdvertising()->start();
  Serial.println("BLE ready");

  delay(2000);
}

// ========================
// LOOP
// ========================

void loop() {

  // SOIL MOISTURE
  int soilRaw = readSmooth(SOIL_PIN);
  int moisture = map(soilRaw, dryValue, wetValue, 0, 100);
  moisture = constrain(moisture, 0, 100);

  // SLIDE POT
  int slideRaw = readSmooth(SLIDE_PIN);
  float position = slideRaw / 4095.0;
  position = 1.0 - position;
  float distanceMM = position * maxDistanceMM;

  // TEMPERATURE
  tempSensors.requestTemperatures();
  float tempC = tempSensors.getTempCByIndex(0);

  // LOAD CELL
  scale.set_scale(calibration_factor);
  float weight = scale.get_units(10);

  // SERIAL
  Serial.println("=========== SENSOR DATA ===========");
  Serial.print("Soil: "); Serial.print(moisture); Serial.print("% (raw "); Serial.print(soilRaw); Serial.println(")");
  Serial.print("Distance: "); Serial.print(distanceMM, 1); Serial.println(" mm");
  Serial.print("Temp: "); Serial.print(tempC); Serial.println(" C");
  Serial.print("Weight: "); Serial.print(weight); Serial.println(" g");
  Serial.println("===================================");
  Serial.println();

  // DISPLAY
  display.clearDisplay();
  display.setCursor(0,0);
  display.print("Soil:"); display.print(moisture); display.println("%");
  display.print("Dist:"); display.print(distanceMM,0); display.println("mm");
  display.print("Temp:"); display.print(tempC,1); display.println("C");
  display.print("W:"); display.print(weight,0); display.println("g");
  display.display();

  // BLE NOTIFY
  if (deviceConnected) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.1f,%.1f,%d,%.1f", tempC, distanceMM, moisture, weight);
    pCharacteristic->setValue(buf);
    pCharacteristic->notify();
  }

  delay(1000);
}
