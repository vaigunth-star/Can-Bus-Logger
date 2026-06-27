
#include <SPI.h>
#include <mcp_can.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "SD.h"
#define MCP2515_CS    5     /
#define MCP2515_INT   4     

#define SD_CS         15    

#define OLED_SDA      21
#define OLED_SCL      22
#define OLED_RESET    -1    
#define OLED_ADDRESS  0x3C


MCP_CAN CAN(MCP2515_CS);
Adafruit_SSD1306 display(128, 64, &Wire, OLED_RESET);


File logFile;
const char* LOG_FILENAME = "/can_log.csv";
unsigned long messageCount = 0;
unsigned long startTime    = 0;

#define TX_INTERVAL_MS   2000
unsigned long lastTxTime = 0;

String uptimeString() {
  unsigned long secs = (millis() - startTime) / 1000;
  unsigned int  h = secs / 3600;
  unsigned int  m = (secs % 3600) / 60;
  unsigned int  s = secs % 60;
  char buf[10];
  sprintf(buf, "%02u:%02u:%02u", h, m, s);
  return String(buf);
}

void updateDisplay(unsigned long canId, byte len, byte* buf) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print("CAN Logger  ");
  display.print(uptimeString());
  display.drawFastHLine(0, 10, 128, SSD1306_WHITE);
  display.setCursor(0, 14);
  display.print("ID: 0x");
  display.print(canId, HEX);
  display.print("  DLC: ");
  display.print(len);
  display.setCursor(0, 26);
  display.print("Data: ");
  for (byte i = 0; i < len && i < 8; i++) {
    if (buf[i] < 0x10) display.print("0");
    display.print(buf[i], HEX);
    if (i < len - 1) display.print(" ");
  }
  display.setCursor(0, 38);
  display.print("Frames: ");
  display.print(messageCount);
  display.setCursor(0, 50);
  display.print(logFile ? "SD: Logging" : "SD: Error");

  display.display();
}

void logToSD(unsigned long canId, bool isExtended, byte len, byte* buf) {
  if (!logFile) return;
  logFile.print(millis());
  logFile.print(",");
  logFile.print("0x");
  logFile.print(canId, HEX);
  logFile.print(",");
  logFile.print(isExtended ? "EXT" : "STD");
  logFile.print(",");
  logFile.print(len);

  for (byte i = 0; i < 8; i++) {
    logFile.print(",");
    if (i < len) {
      logFile.print("0x");
      if (buf[i] < 0x10) logFile.print("0");
      logFile.print(buf[i], HEX);
    } else {
      logFile.print("--");  
    }
  }
  logFile.println();
  logFile.flush();           
}

void sendHeartbeat() {
  byte txData[4];
  unsigned long upSecs = (millis() - startTime) / 1000;
  txData[0] = (upSecs >> 24) & 0xFF;
  txData[1] = (upSecs >> 16) & 0xFF;
  txData[2] = (upSecs >>  8) & 0xFF;
  txData[3] =  upSecs        & 0xFF;
  byte result = CAN.sendMsgBuf(0x100, 0, 4, txData);  
  if (result == CAN_OK) {
    Serial.println("[TX] Heartbeat sent — uptime: " + String(upSecs) + "s");
  } else {
    Serial.println("[TX] Send failed, error: " + String(result));
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n==============================");
  Serial.println(" CAN Bus Data Logger — Boot  ");
  Serial.println("==============================");
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("[ERROR] OLED not found");
  } else {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(10, 20);
    display.println("CAN Bus Logger");
    display.setCursor(10, 35);
    display.println("Initialising...");
    display.display();
  }
  if (!SD.begin(SD_CS)) {
    Serial.println("[WARN] SD card not found — logging disabled");
  } else {
    Serial.println("[OK] SD card mounted");
    logFile = SD.open(LOG_FILENAME, FILE_APPEND);
    if (logFile) {
      if (logFile.size() == 0) {
        logFile.println("Timestamp_ms,CAN_ID,Frame_Type,DLC,D0,D1,D2,D3,D4,D5,D6,D7");
        logFile.flush();
      }
      Serial.println("[OK] Log file opened: " + String(LOG_FILENAME));
    } else {
      Serial.println("[ERROR] Could not open log file");
    }
  }

  while (CAN.begin(MCP_ANY, CAN_500KBPS, MCP_8MHZ) != CAN_OK) {
    Serial.println("[WAIT] CAN init failed, retrying...");
    delay(1000);
  }
  CAN.setMode(MCP_NORMAL);
  pinMode(MCP2515_INT, INPUT);
  Serial.println("[OK] CAN bus initialised at 500 kbps");

  startTime = millis();

  display.clearDisplay();
  display.setCursor(10, 25);
  display.println("Ready. Listening...");
  display.display();
  delay(1000);
}

void loop() {
  if (!digitalRead(MCP2515_INT)) {             
    unsigned long canId;
    byte          frameType;
    byte          len = 0;
    byte          rxBuf[8] = {0};

    if (CAN.readMsgBuf(&canId, &frameType, &len, rxBuf) == CAN_OK) {
      messageCount++;
      bool isExtended = (frameType == CAN_EXTID);
      
      Serial.print("[RX] #");
      Serial.print(messageCount);
      Serial.print("  ID: 0x");
      Serial.print(canId, HEX);
      Serial.print(isExtended ? " [EXT]" : " [STD]");
      Serial.print("  DLC: ");
      Serial.print(len);
      Serial.print("  Data:");
      for (byte i = 0; i < len; i++) {
        Serial.print(" 0x");
        if (rxBuf[i] < 0x10) Serial.print("0");
        Serial.print(rxBuf[i], HEX);
      }
      Serial.println();

      updateDisplay(canId, len, rxBuf);
      logToSD(canId, isExtended, len, rxBuf);
    }
  }
  if (millis() - lastTxTime >= TX_INTERVAL_MS) {
    lastTxTime = millis();
    sendHeartbeat();
  }
}
