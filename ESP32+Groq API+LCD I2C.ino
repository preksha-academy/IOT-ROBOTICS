#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ==========================================
//   APNI DETAILS YAHAN BHARO
// ==========================================
const char* ssid     = "APNA_WIFI_NAME";
const char* password = "APNA_WIFI_PASSWORD";
const char* groqKey  = "gsk_APNI_GROQ_API_KEY"; // console.groq.com se lo
// ==========================================

// Groq API Settings — OpenAI se sirf yeh badla!
const char* groqHost    = "api.groq.com";
const char* groqPath    = "/openai/v1/chat/completions";
const char* groqModel   = "llama-3.1-8b-instant"; // sabse fast model
const int   httpsPort   = 443;

// LCD Settings — apna address use karo (0x27 ya 0x3F)
#define LCD_ADDRESS 0x27
#define LCD_COLS    16
#define LCD_ROWS    2
LiquidCrystal_I2C lcd(LCD_ADDRESS, LCD_COLS, LCD_ROWS);

WiFiClientSecure client;

// ==========================================
// LCD Helper Functions
// ==========================================
void showLCD(String line1, String line2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1.substring(0, LCD_COLS));
  if (line2 != "") {
    lcd.setCursor(0, 1);
    lcd.print(line2.substring(0, LCD_COLS));
  }
}

void scrollReply(String text) {
  text.trim();
  int len = text.length();

  // Puri text ko 2-line chunks mein dikhao
  for (int i = 0; i < len; i += (LCD_COLS * 2)) {
    lcd.clear();

    // Line 1
    lcd.setCursor(0, 0);
    String l1 = text.substring(i, min(i + LCD_COLS, len));
    lcd.print(l1);

    // Line 2
    if (i + LCD_COLS < len) {
      lcd.setCursor(0, 1);
      String l2 = text.substring(i + LCD_COLS,
                  min(i + (LCD_COLS * 2), len));
      lcd.print(l2);
    }
    delay(2500); // har chunk 2.5 sec dikhao
  }

  showLCD("Done!", "Ask me again..");
}

// ==========================================
// WiFi Connect
// ==========================================
void connectWiFi() {
  showLCD("Connecting..", "WiFi...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500);
    Serial.print(".");
    tries++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n✅ WiFi Connected: " + WiFi.localIP().toString());
    showLCD("WiFi OK!", WiFi.localIP().toString());
    delay(2000);
  } else {
    Serial.println("\n❌ WiFi Failed!");
    showLCD("WiFi FAIL!", "Check password");
    while (true) delay(500);
  }
}

// ==========================================
// Groq API Call — FIXED VERSION
// ==========================================
String askGroq(String prompt) {
  showLCD("Groq AI...", "Thinking...");
  Serial.println("\n📤 Sending to Groq: " + prompt);

  // Prompt sanitize karo
  prompt.replace("\"", "'");
  prompt.replace("\n", " ");
  prompt.replace("\r", "");
  prompt.trim();

  client.setInsecure(); // SSL verify skip

  Serial.println("🔗 Connecting to api.groq.com...");
  if (!client.connect(groqHost, httpsPort)) {
    Serial.println("❌ Connection to Groq failed!");
    showLCD("Groq Error!", "No connection");
    return "Connection failed!";
  }
  Serial.println("✅ Connected to Groq!");

  // JSON Payload banana
  // System prompt: short reply dena bola hai LCD ke liye
  String payload = "{";
  payload += "\"model\":\"" + String(groqModel) + "\",";
  payload += "\"messages\":[";
  payload += "{\"role\":\"system\",\"content\":\"Reply in max 120 chars. Be concise and clear.\"},";
  payload += "{\"role\":\"user\",\"content\":\"" + prompt + "\"}";
  payload += "],";
  payload += "\"max_tokens\":80,";
  payload += "\"temperature\":0.7";
  payload += "}";

  Serial.println("📦 Payload: " + payload);

  // ✅ FIX 1: HTTP/1.0 use karo (no chunked encoding)
  String httpReq  = "POST " + String(groqPath) + " HTTP/1.0\r\n";
  httpReq += "Host: " + String(groqHost) + "\r\n";
  httpReq += "Authorization: Bearer " + String(groqKey) + "\r\n";
  httpReq += "Content-Type: application/json\r\n";
  httpReq += "Content-Length: " + String(payload.length()) + "\r\n";
  httpReq += "Connection: close\r\n";
  httpReq += "\r\n";
  httpReq += payload;

  client.print(httpReq);
  Serial.println("📨 Request sent! Waiting for response...");

  // ✅ FIX 2: Improved response reading with timeout
  String response = "";
  unsigned long startTime = millis();

  // Pehle headers skip karo
  while (client.connected() && millis() - startTime < 15000) {
    if (client.available()) {
      String line = client.readStringUntil('\n');
      if (line == "\r") {
        Serial.println("📋 Headers received, reading body...");
        break; // Headers khatam, body shuru
      }
    }
  }

  // Ab body padho
  startTime = millis();
  while ((client.connected() || client.available())
          && millis() - startTime < 10000) {
    while (client.available()) {
      char c = client.read();
      response += c;
    }
    delay(5);
  }

  client.stop();
  Serial.println("📥 Raw Response Length: " + String(response.length()));
  Serial.println("📥 Raw Response: " + response.substring(0, 200));

  // ✅ FIX 3: JSON body extract karo properly
  int jsonStart = response.indexOf('{');
  int jsonEnd   = response.lastIndexOf('}');

  if (jsonStart == -1 || jsonEnd == -1) {
    Serial.println("❌ No JSON found in response!");
    Serial.println("Full response: " + response);
    return "No JSON reply!";
  }

  String jsonBody = response.substring(jsonStart, jsonEnd + 1);
  Serial.println("🔍 JSON Body: " + jsonBody.substring(0, 300));

  // ✅ FIX 4: Bada JsonDocument
  DynamicJsonDocument doc(8192);
  DeserializationError err = deserializeJson(doc, jsonBody);

  if (err) {
    Serial.println("❌ JSON Parse Error: " + String(err.f_str()));
    return "Parse error: " + String(err.f_str());
  }

  // Error check karo pehle
  if (doc.containsKey("error")) {
    String errMsg = doc["error"]["message"].as<String>();
    Serial.println("❌ API Error: " + errMsg);
    return "API Error: " + errMsg.substring(0, 30);
  }

  // Reply nikalo
  const char* content = doc["choices"][0]["message"]["content"];
  if (!content) {
    Serial.println("❌ Content field empty!");
    return "Empty content!";
  }

  String reply = String(content);
  reply.trim();
  Serial.println("✅ Groq Reply: " + reply);
  return reply;
}

// ==========================================
// SETUP
// ==========================================
void setup() {
  Serial.begin(115200);
  delay(1000);

  // LCD Init
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();

  showLCD("ESP32 + Groq", "AI Chatbot v2");
  delay(2000);

  connectWiFi();

  showLCD("Groq Ready!", "Type a question");

  Serial.println("\n================================");
  Serial.println("   ESP32 + Groq AI Chatbot");
  Serial.println("   Model: llama-3.1-8b-instant");
  Serial.println("================================");
  Serial.println("Serial Monitor mein sawaal likho");
  Serial.println("Baud Rate: 115200");
  Serial.println("Line Ending: Both NL & CR");
  Serial.println("================================\n");
}

// ==========================================
// LOOP
// ==========================================
void loop() {
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim();

    if (input.length() < 1) return;

    Serial.println("\n👤 Aap: " + input);
    showLCD("Aap:", input.substring(0, LCD_COLS));
    delay(800);

    // Groq se reply lo
    String reply = askGroq(input);

    Serial.println("🤖 Groq: " + reply);
    Serial.println("--------------------------------\n");

    // LCD par scroll karke dikhao
    scrollReply(reply);
  }

  delay(50);
}
