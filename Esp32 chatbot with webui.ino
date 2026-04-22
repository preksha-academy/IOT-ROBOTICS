/*
 * ╔══════════════════════════════════════════════════════════════════╗
 * ║          PREKSHA AI — ULTRA SMART ESP32 CHAT BOT v3.0           ║
 * ║                                                                  ║
 * ║  Credits : Pratik Khatri  ·  CTO  ·  Preksha Academy            ║
 * ║  Website : https://preksha.tech                                  ║
 * ║  Supports: Gemini · Groq · OpenRouter · Custom OpenAI           ║
 * ║  Features: NVS Persistence · Multi-Provider · Settings Panel    ║
 * ║            Conversation Memory · Markdown Render · Dark Theme   ║
 * ╚══════════════════════════════════════════════════════════════════╝
 */

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_system.h>

// ─────────────────────────────────────────────────────────────────────
//  DEFAULT CONFIG  (all overridable from the Settings Panel in the UI)
// ─────────────────────────────────────────────────────────────────────
#define DEFAULT_SSID        "YOUR_WIFI_SSID"
#define DEFAULT_PASS        "YOUR_WIFI_PASSWORD"
#define DEFAULT_PROVIDER    "gemini"          // gemini | groq | openrouter | custom
#define DEFAULT_GEMINI_KEY  "YOUR_GEMINI_KEY"
#define DEFAULT_GROQ_KEY    "YOUR_GROQ_KEY"
#define DEFAULT_OR_KEY      "YOUR_OPENROUTER_KEY"
#define DEFAULT_CUSTOM_URL  "https://api.openai.com/v1/chat/completions"
#define DEFAULT_CUSTOM_KEY  "YOUR_OPENAI_KEY"
#define DEFAULT_MAX_TOKENS  400
#define NVS_NAMESPACE       "preksha"
#define MAX_HISTORY_TURNS   8      // pairs of user+model
#define JSON_BUFFER         10240  // bytes for response parsing
#define HTTP_TIMEOUT_MS     20000

WebServer  server(80);
Preferences prefs;

// ─────────────────────────────────────────────────────────────────────
//  RUNTIME CONFIG  (loaded from NVS at boot, saved via Settings Panel)
// ─────────────────────────────────────────────────────────────────────
struct Config {
  String provider;
  String geminiKey;
  String groqKey;
  String openrouterKey;
  String customUrl;
  String customKey;
  String geminiModel;
  String groqModel;
  String openrouterModel;
  String systemPrompt;
  int    maxTokens;
  float  temperature;
  String tone;
  bool   memoryEnabled;
  String wifiSSID;
  String wifiPass;
} cfg;

// ─────────────────────────────────────────────────────────────────────
//  CONVERSATION MEMORY
// ─────────────────────────────────────────────────────────────────────
struct Turn { String role; String text; };
Turn   history[MAX_HISTORY_TURNS * 2];
int    historyCount = 0;
int    totalQuestions = 0;
unsigned long bootTime = 0;

// ─────────────────────────────────────────────────────────────────────
//  NVS HELPERS
// ─────────────────────────────────────────────────────────────────────
void loadConfig() {
  prefs.begin(NVS_NAMESPACE, true);
  cfg.provider          = prefs.getString("provider",    DEFAULT_PROVIDER);
  cfg.geminiKey         = prefs.getString("gemKey",      DEFAULT_GEMINI_KEY);
  cfg.groqKey           = prefs.getString("groqKey",     DEFAULT_GROQ_KEY);
  cfg.openrouterKey     = prefs.getString("orKey",       DEFAULT_OR_KEY);
  cfg.customUrl         = prefs.getString("custUrl",     DEFAULT_CUSTOM_URL);
  cfg.customKey         = prefs.getString("custKey",     DEFAULT_CUSTOM_KEY);
  cfg.geminiModel       = prefs.getString("gemModel",    "gemini-2.5-flash-lite");
  cfg.groqModel         = prefs.getString("groqModel",   "llama-3.3-70b-versatile");
  cfg.openrouterModel   = prefs.getString("orModel",     "meta-llama/llama-4-scout");
  cfg.systemPrompt      = prefs.getString("sysPrompt",
    "You are Preksha AI, a smart assistant for Preksha Academy — "
    "a skill development academy in Mirzapur, UP, India. "
    "Be helpful, concise, and friendly. Answer any general questions too.");
  cfg.maxTokens         = prefs.getInt("maxTok",     DEFAULT_MAX_TOKENS);
  cfg.temperature       = prefs.getFloat("temp",     0.7f);
  cfg.tone              = prefs.getString("tone",    "default");
  cfg.memoryEnabled     = prefs.getBool("memory",    true);
  cfg.wifiSSID          = prefs.getString("wSSID",   DEFAULT_SSID);
  cfg.wifiPass          = prefs.getString("wPass",   DEFAULT_PASS);
  prefs.end();
}

void saveConfig() {
  prefs.begin(NVS_NAMESPACE, false);
  prefs.putString("provider",  cfg.provider);
  prefs.putString("gemKey",    cfg.geminiKey);
  prefs.putString("groqKey",   cfg.groqKey);
  prefs.putString("orKey",     cfg.openrouterKey);
  prefs.putString("custUrl",   cfg.customUrl);
  prefs.putString("custKey",   cfg.customKey);
  prefs.putString("gemModel",  cfg.geminiModel);
  prefs.putString("groqModel", cfg.groqModel);
  prefs.putString("orModel",   cfg.openrouterModel);
  prefs.putString("sysPrompt", cfg.systemPrompt);
  prefs.putInt("maxTok",       cfg.maxTokens);
  prefs.putFloat("temp",       cfg.temperature);
  prefs.putString("tone",      cfg.tone);
  prefs.putBool("memory",      cfg.memoryEnabled);
  prefs.putString("wSSID",     cfg.wifiSSID);
  prefs.putString("wPass",     cfg.wifiPass);
  prefs.end();
}

// ─────────────────────────────────────────────────────────────────────
//  HISTORY HELPERS
// ─────────────────────────────────────────────────────────────────────
void addToHistory(const String& role, const String& text) {
  int max = MAX_HISTORY_TURNS * 2;
  if (historyCount < max) {
    history[historyCount++] = {role, text};
  } else {
    for (int i = 2; i < max; i++) history[i - 2] = history[i];
    history[max - 2] = {role, text};
    historyCount = max;
    // fix count after shift
    history[max - 2] = {role, text};
    historyCount = max;
  }
}

void clearHistory() { historyCount = 0; }

// JSON-escape a raw string
String jsonEscape(const String& s) {
  String out;
  out.reserve(s.length() + 32);
  for (char c : s) {
    if      (c == '"')  out += "\\\"";
    else if (c == '\\') out += "\\\\";
    else if (c == '\n') out += "\\n";
    else if (c == '\r') continue;
    else if (c == '\t') out += "\\t";
    else                out += c;
  }
  return out;
}

// Tone prefix injected into system prompt
String tonePrefix(const String& tone) {
  if (tone == "formal")   return "Always respond formally and professionally. ";
  if (tone == "casual")   return "Be casual, fun, and use light humour. ";
  if (tone == "brief")    return "Keep every answer under 2 sentences. ";
  if (tone == "teacher")  return "Explain everything as if teaching a student step by step. ";
  if (tone == "hinglish") return "Reply in Hinglish (mix of Hindi and English). ";
  return "";
}

// ─────────────────────────────────────────────────────────────────────
//  PROVIDER ROUTING — returns answer string
// ─────────────────────────────────────────────────────────────────────

/* ── GEMINI (Google) ── */
String callGemini(const String& question) {
  String url = "https://generativelanguage.googleapis.com/v1beta/models/"
               + cfg.geminiModel + ":generateContent?key=" + cfg.geminiKey;

  String sysText = jsonEscape(tonePrefix(cfg.tone) + cfg.systemPrompt);
  String contents = "";

  // system seed turns
  contents += "{\"role\":\"user\",\"parts\":[{\"text\":\"" + sysText + "\"}]},";
  contents += "{\"role\":\"model\",\"parts\":[{\"text\":\"Understood, I am Preksha AI.\"}]}";

  if (cfg.memoryEnabled) {
    for (int i = 0; i < historyCount; i++) {
      contents += ",{\"role\":\"" + history[i].role + "\",\"parts\":[{\"text\":\""
                  + jsonEscape(history[i].text) + "\"}]}";
    }
  }
  contents += ",{\"role\":\"user\",\"parts\":[{\"text\":\"" + jsonEscape(question) + "\"}]}";

  String payload = "{\"contents\":[" + contents + "],"
                   "\"generationConfig\":{"
                   "\"maxOutputTokens\":" + cfg.maxTokens + ","
                   "\"temperature\":"     + String(cfg.temperature, 2) + "}}";

  HTTPClient http;
  String result = "Gemini: connection failed.";
  if (http.begin(url)) {
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(HTTP_TIMEOUT_MS);
    int code = http.POST(payload);
    if (code == HTTP_CODE_OK) {
      DynamicJsonDocument doc(JSON_BUFFER);
      auto err = deserializeJson(doc, http.getStream());
      if (!err) {
        const char* txt = doc["candidates"][0]["content"]["parts"][0]["text"];
        result = txt ? String(txt) : "No content in response.";
      } else result = "JSON error: " + String(err.c_str());
    } else {
      String body = http.getString();
      DynamicJsonDocument edoc(1024);
      if (!deserializeJson(edoc, body)) {
        const char* msg = edoc["error"]["message"];
        result = msg ? "Gemini API: " + String(msg) : "HTTP " + String(code);
      } else result = "HTTP " + String(code);
    }
    http.end();
  }
  return result;
}

/* ── OPENAI-COMPATIBLE  (Groq / OpenRouter / Custom) ── */
String callOpenAICompat(const String& url, const String& bearerKey,
                        const String& model, const String& question,
                        const String& extraHeaders = "") {
  String sysContent = jsonEscape(tonePrefix(cfg.tone) + cfg.systemPrompt);
  String msgs = "[{\"role\":\"system\",\"content\":\"" + sysContent + "\"}";

  if (cfg.memoryEnabled) {
    for (int i = 0; i < historyCount; i++) {
      msgs += ",{\"role\":\"" + history[i].role + "\",\"content\":\""
              + jsonEscape(history[i].text) + "\"}";
    }
  }
  msgs += ",{\"role\":\"user\",\"content\":\"" + jsonEscape(question) + "\"}]";

  String payload = "{\"model\":\"" + model + "\","
                   "\"messages\":" + msgs + ","
                   "\"max_tokens\":" + cfg.maxTokens + ","
                   "\"temperature\":"+ String(cfg.temperature, 2) + "}";

  HTTPClient http;
  String result = "Provider: connection failed.";
  if (http.begin(url)) {
    http.addHeader("Content-Type",  "application/json");
    http.addHeader("Authorization", "Bearer " + bearerKey);
    if (extraHeaders.length()) {
      // format: "Key: Value\nKey2: Value2"
      int start = 0;
      while (start < (int)extraHeaders.length()) {
        int nl  = extraHeaders.indexOf('\n', start);
        String line = (nl == -1) ? extraHeaders.substring(start) : extraHeaders.substring(start, nl);
        int colon = line.indexOf(':');
        if (colon > 0) http.addHeader(line.substring(0, colon).trim(), line.substring(colon + 1).trim());
        if (nl == -1) break;
        start = nl + 1;
      }
    }
    http.setTimeout(HTTP_TIMEOUT_MS);
    int code = http.POST(payload);
    if (code == HTTP_CODE_OK) {
      DynamicJsonDocument doc(JSON_BUFFER);
      auto err = deserializeJson(doc, http.getStream());
      if (!err) {
        const char* txt = doc["choices"][0]["message"]["content"];
        result = txt ? String(txt) : "No content in response.";
      } else result = "JSON error: " + String(err.c_str());
    } else {
      result = "HTTP " + String(code) + ": " + http.getString().substring(0, 200);
    }
    http.end();
  }
  return result;
}

/* ── DISPATCHER ── */
String askAI(const String& question) {
  String answer;
  if      (cfg.provider == "gemini")      answer = callGemini(question);
  else if (cfg.provider == "groq")        answer = callOpenAICompat(
      "https://api.groq.com/openai/v1/chat/completions",
      cfg.groqKey, cfg.groqModel, question);
  else if (cfg.provider == "openrouter")  answer = callOpenAICompat(
      "https://openrouter.ai/api/v1/chat/completions",
      cfg.openrouterKey, cfg.openrouterModel, question,
      "HTTP-Referer: https://preksha.tech\nX-Title: Preksha AI");
  else                                    answer = callOpenAICompat(
      cfg.customUrl, cfg.customKey, "gpt-4o-mini", question);

  if (answer.length() && !answer.startsWith("HTTP") &&
      !answer.startsWith("JSON") && !answer.startsWith("Gemini") &&
      !answer.startsWith("Provider")) {
    if (cfg.memoryEnabled) {
      addToHistory("user",      question);
      addToHistory("assistant", answer);
    }
    totalQuestions++;
  }
  return answer;
}

// ─────────────────────────────────────────────────────────────────────
//  FULL HTML  ─  Preksha Academy Theme + Ultra Feature UI
// ─────────────────────────────────────────────────────────────────────
const char PROGMEM index_html[] = R"HTMLEOF(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>Preksha AI · ESP32 SmartChat</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link href="https://fonts.googleapis.com/css2?family=Inter:wght@300;400;500;600;700;800&family=JetBrains+Mono:wght@400;500&display=swap" rel="stylesheet">
<style>
/* ════════════════════════════════════════════
   PREKSHA ACADEMY DESIGN TOKENS
═══════════════════════════════════════════ */
:root{
  --bg0:#060c06; --bg1:#0d150d; --bg2:#111a11;
  --bg3:#172117; --bg4:#1d2a1d; --bg5:#223022;
  --g1:#22c55e;  --g2:#16a34a; --g3:#15803d;
  --g4:#166534;  --t1:#10b981; --t2:#059669;
  --lime:#84cc16; --amber:#f59e0b;
  --red:#ef4444;  --blue:#3b82f6;
  --tx0:#f0fdf4; --tx1:#dcfce7; --tx2:#86efac;
  --tx3:#4ade80; --tx4:#166534;
  --bdr:rgba(34,197,94,.15); --bdrs:rgba(34,197,94,.3);
  --glow:rgba(34,197,94,.12); --glow2:rgba(34,197,94,.25);
  --grad1:linear-gradient(135deg,#16a34a,#059669);
  --grad2:linear-gradient(135deg,#15803d,#065f46);
  --shadow:0 8px 32px rgba(0,0,0,.6);
  --r-xl:20px; --r-lg:14px; --r-md:10px; --r-sm:7px;
  --font:'Inter',sans-serif;
  --mono:'JetBrains Mono',monospace;
}
*{margin:0;padding:0;box-sizing:border-box;}
html,body{height:100dvh;overflow:hidden;}
body{
  font-family:var(--font);
  background:var(--bg0);
  color:var(--tx0);
  display:flex; flex-direction:column;
}
/* animated BG */
body::before{
  content:''; position:fixed; inset:0; z-index:0; pointer-events:none;
  background-image:
    linear-gradient(rgba(34,197,94,.025) 1px,transparent 1px),
    linear-gradient(90deg,rgba(34,197,94,.025) 1px,transparent 1px);
  background-size:44px 44px;
  mask-image:radial-gradient(ellipse at 50% 0%,black 40%,transparent 80%);
}
/* ── SCROLLBAR ── */
::-webkit-scrollbar{width:5px;height:5px;}
::-webkit-scrollbar-track{background:transparent;}
::-webkit-scrollbar-thumb{background:var(--bdrs);border-radius:3px;}

/* ════════ TOP NAV ════════ */
.nav{
  position:relative; z-index:100; flex-shrink:0;
  height:60px; padding:0 16px;
  display:flex; align-items:center; justify-content:space-between;
  background:rgba(6,12,6,.88); backdrop-filter:blur(24px);
  border-bottom:1px solid var(--bdr);
}
.nav-brand{display:flex;align-items:center;gap:10px;}
.nav-logo{
  width:36px;height:36px; border-radius:10px;
  background:var(--grad1); display:flex;align-items:center;justify-content:center;
  font-weight:800; font-size:1.1rem; color:#fff;
  box-shadow:0 0 18px var(--glow2);
}
.nav-info .nav-title{font-size:.95rem;font-weight:700;color:var(--tx0);}
.nav-info .nav-sub{font-size:.65rem;color:var(--tx4);margin-top:1px;}
.nav-right{display:flex;align-items:center;gap:8px;}
.pill{
  display:flex;align-items:center;gap:5px;
  background:rgba(34,197,94,.08); border:1px solid var(--bdr);
  border-radius:999px; padding:4px 11px;
  font-size:.7rem; color:var(--g1); font-weight:500;
}
.dot{
  width:6px;height:6px; background:var(--g1);
  border-radius:50%; animation:pulse 2s infinite;
}
@keyframes pulse{
  0%,100%{box-shadow:0 0 0 0 var(--glow2);}
  50%{box-shadow:0 0 0 5px transparent;}
}
.icon-btn{
  width:34px;height:34px; border-radius:8px;
  background:rgba(34,197,94,.06); border:1px solid var(--bdr);
  color:var(--tx2); cursor:pointer; font-size:.95rem;
  display:flex;align-items:center;justify-content:center;
  transition:all .18s;
}
.icon-btn:hover{background:var(--glow2);color:var(--g1);border-color:var(--bdrs);}

/* ════════ LAYOUT ════════ */
.layout{display:flex;flex:1;overflow:hidden;position:relative;z-index:1;}

/* ════════ LEFT SIDEBAR ════════ */
.sidebar{
  width:0;overflow:hidden;flex-shrink:0;
  background:var(--bg1); border-right:1px solid var(--bdr);
  display:flex;flex-direction:column;
  transition:width .28s cubic-bezier(.4,0,.2,1);
}
.sidebar.open{width:300px;}
.sb-inner{
  width:300px; height:100%;
  overflow-y:auto; padding:14px 12px;
  display:flex;flex-direction:column;gap:10px;
}
.sb-sec{margin-bottom:2px;}
.sb-lbl{
  font-size:.65rem;font-weight:700;
  text-transform:uppercase;letter-spacing:.09em;
  color:var(--tx4);margin-bottom:7px;
  display:flex;align-items:center;gap:5px;
}
/* Stat cards */
.stat-grid{display:grid;grid-template-columns:1fr 1fr;gap:7px;}
.stat-card{
  background:var(--bg3); border:1px solid var(--bdr);
  border-radius:var(--r-md); padding:10px 12px;
}
.stat-val{font-size:1.15rem;font-weight:700;color:var(--g1);}
.stat-lbl{font-size:.65rem;color:var(--tx4);margin-top:2px;}
/* Provider selector */
.prov-grid{display:grid;grid-template-columns:1fr 1fr;gap:6px;}
.prov-btn{
  background:var(--bg3); border:1px solid var(--bdr);
  border-radius:var(--r-md); padding:9px 6px;
  text-align:center; cursor:pointer; transition:all .18s;
  display:flex;flex-direction:column;align-items:center;gap:3px;
}
.prov-btn .prov-icon{font-size:1.3rem;}
.prov-btn .prov-name{font-size:.68rem;font-weight:600;color:var(--tx2);}
.prov-btn.active,.prov-btn:hover{
  background:rgba(34,197,94,.12); border-color:var(--bdrs); color:var(--g1);
  box-shadow:0 0 12px var(--glow);
}
.prov-btn.active .prov-name{color:var(--g1);}
/* Form controls */
.form-group{margin-bottom:6px;}
.form-label{font-size:.72rem;color:var(--tx2);margin-bottom:4px;display:block;font-weight:500;}
.form-input,.form-select,.form-textarea{
  width:100%; padding:8px 11px;
  background:var(--bg4); border:1px solid var(--bdr);
  border-radius:var(--r-md); color:var(--tx0);
  font-family:var(--font); font-size:.78rem; outline:none;
  transition:border-color .18s;
}
.form-input:focus,.form-select:focus,.form-textarea:focus{
  border-color:var(--bdrs); box-shadow:0 0 0 3px rgba(34,197,94,.06);
}
.form-input[type=password]{font-family:var(--mono);}
.form-textarea{resize:vertical;min-height:70px;line-height:1.4;}
.form-select{cursor:pointer;}
/* Slider */
.range-row{display:flex;justify-content:space-between;align-items:center;margin-bottom:4px;}
.range-lbl{font-size:.72rem;color:var(--tx2);font-weight:500;}
.range-val{font-size:.72rem;color:var(--g1);font-weight:700;
  background:rgba(34,197,94,.1);border:1px solid var(--bdr);
  padding:1px 7px;border-radius:999px;}
input[type=range]{width:100%;accent-color:var(--g1);cursor:pointer;background:transparent;}
/* Toggle */
.toggle-row{
  display:flex;justify-content:space-between;align-items:center;
  padding:7px 10px; background:var(--bg3); border:1px solid var(--bdr);
  border-radius:var(--r-md);
}
.toggle-info .t-title{font-size:.78rem;font-weight:600;color:var(--tx0);}
.toggle-info .t-sub{font-size:.65rem;color:var(--tx4);margin-top:1px;}
.toggle{position:relative;width:40px;height:22px;flex-shrink:0;}
.toggle input{opacity:0;width:0;height:0;}
.toggle-slider{
  position:absolute;inset:0;cursor:pointer;
  background:var(--bg5); border:1px solid var(--bdr);
  border-radius:999px; transition:.25s;
}
.toggle-slider:before{
  content:'';position:absolute;left:3px;top:3px;
  width:14px;height:14px; background:var(--tx4);
  border-radius:50%; transition:.25s;
}
.toggle input:checked ~ .toggle-slider{background:rgba(34,197,94,.25);border-color:var(--bdrs);}
.toggle input:checked ~ .toggle-slider:before{background:var(--g1);transform:translateX(18px);}
/* Tone buttons */
.tone-grid{display:grid;grid-template-columns:1fr 1fr 1fr;gap:5px;}
.tone-btn{
  padding:6px 5px; border-radius:var(--r-sm);
  background:var(--bg3); border:1px solid var(--bdr);
  color:var(--tx2); font-size:.68rem;font-weight:500;
  cursor:pointer;transition:all .18s;text-align:center;
}
.tone-btn.active,.tone-btn:hover{
  background:rgba(34,197,94,.12);color:var(--g1);border-color:var(--bdrs);
}
/* Save button */
.save-btn{
  width:100%; padding:10px; border-radius:var(--r-md);
  background:var(--grad1); color:#fff; border:none;
  font-weight:700; font-size:.82rem; cursor:pointer;
  transition:all .2s; box-shadow:0 4px 14px rgba(22,163,74,.35);
}
.save-btn:hover{box-shadow:0 6px 20px rgba(22,163,74,.5);transform:translateY(-1px);}
.save-btn:active{transform:translateY(0);}
/* divider */
.sb-div{border:none;border-top:1px solid var(--bdr);margin:3px 0;}
/* credits */
.credits{
  background:linear-gradient(135deg,rgba(34,197,94,.08),rgba(16,185,129,.04));
  border:1px solid var(--bdr); border-radius:var(--r-lg);
  padding:14px; text-align:center;
}
.cred-avatar{
  width:48px;height:48px;background:var(--grad1);
  border-radius:50%; display:flex;align-items:center;justify-content:center;
  font-size:1.3rem;font-weight:800;color:#fff; margin:0 auto 8px;
  box-shadow:0 0 20px var(--glow2);
}
.cred-name{font-size:.95rem;font-weight:800;color:var(--g1);}
.cred-role{font-size:.7rem;color:var(--t1);margin-top:2px;font-weight:500;}
.cred-org{font-size:.75rem;color:var(--tx2);margin-top:3px;font-weight:600;}
.cred-chips{display:flex;gap:5px;justify-content:center;margin-top:8px;flex-wrap:wrap;}
.cred-chip{
  padding:2px 9px;border-radius:999px;font-size:.65rem;font-weight:600;
  background:rgba(34,197,94,.1);border:1px solid var(--bdr);color:var(--tx2);
}
.cred-link{display:block;margin-top:9px;font-size:.72rem;color:var(--t1);text-decoration:none;}
.cred-link:hover{text-decoration:underline;}

/* ════════ RIGHT PANEL (Settings) ════════ */
.settings-panel{
  width:0;overflow:hidden;flex-shrink:0;
  background:var(--bg1); border-left:1px solid var(--bdr);
  transition:width .28s cubic-bezier(.4,0,.2,1);
}
.settings-panel.open{width:310px;}
.sp-inner{width:310px;height:100%;overflow-y:auto;padding:14px 12px;}
.sp-title{
  font-size:.9rem;font-weight:700;color:var(--g1);
  padding-bottom:10px;border-bottom:1px solid var(--bdr);margin-bottom:12px;
  display:flex;align-items:center;gap:7px;
}

/* ════════ MAIN CHAT ════════ */
.chat-main{flex:1;display:flex;flex-direction:column;overflow:hidden;min-width:0;}
#chat{
  flex:1;overflow-y:auto;padding:18px 16px;
  display:flex;flex-direction:column;gap:14px;
  scroll-behavior:smooth;
}
/* Welcome */
.welcome{
  background:linear-gradient(135deg,rgba(34,197,94,.07),rgba(16,185,129,.03));
  border:1px solid var(--bdr); border-radius:var(--r-xl);
  padding:24px 20px; text-align:center;
}
.wl-icon{font-size:2.8rem;margin-bottom:10px;}
.wl-title{font-size:1.1rem;font-weight:800;color:var(--g1);margin-bottom:5px;}
.wl-sub{font-size:.8rem;color:var(--tx4);line-height:1.6;}
.chips{display:flex;flex-wrap:wrap;gap:7px;justify-content:center;margin-top:14px;}
.chip{
  padding:6px 13px;border-radius:999px;font-size:.73rem;font-weight:500;
  border:1px solid var(--bdr); background:rgba(34,197,94,.05);
  color:var(--tx2);cursor:pointer;transition:all .2s;
}
.chip:hover{
  background:rgba(34,197,94,.15);color:var(--g1);
  border-color:var(--bdrs);transform:translateY(-2px);
}
/* Message rows */
.msg-row{display:flex;gap:9px;align-items:flex-end;max-width:100%;}
.msg-row.user{flex-direction:row-reverse;}
.av{
  width:30px;height:30px;border-radius:50%;flex-shrink:0;
  display:flex;align-items:center;justify-content:center;
  font-size:.8rem;font-weight:700;
}
.av.bot{background:var(--grad1);color:#fff;box-shadow:0 0 10px var(--glow);}
.av.user{background:linear-gradient(135deg,#1d4ed8,#3b82f6);color:#fff;}
.bubble-wrap{display:flex;flex-direction:column;max-width:78%;min-width:60px;}
.msg-row.user .bubble-wrap{align-items:flex-end;}
.bubble{
  padding:11px 15px; border-radius:18px;
  font-size:.85rem;line-height:1.65;word-break:break-word;
}
.bubble.bot{
  background:var(--bg3); border:1px solid var(--bdr);
  border-bottom-left-radius:4px; color:var(--tx0);
}
.bubble.user{
  background:var(--grad1); color:#fff;
  border-bottom-right-radius:4px;
}
/* Markdown in bot bubble */
.bubble.bot code{
  font-family:var(--mono);font-size:.8rem;
  background:rgba(0,0,0,.4);padding:1px 5px;border-radius:4px;color:var(--lime);
}
.bubble.bot pre{
  background:rgba(0,0,0,.5); border:1px solid var(--bdr);
  border-radius:var(--r-md);padding:10px 12px;margin:6px 0;
  overflow-x:auto;
}
.bubble.bot pre code{background:none;padding:0;color:var(--tx1);}
.bubble.bot strong{color:var(--g1);}
.bubble.bot em{color:var(--tx2);}
.bubble.bot h1,.bubble.bot h2,.bubble.bot h3{
  color:var(--g1);margin:6px 0 3px;font-size:.9rem;
}
.bubble.bot ul,.bubble.bot ol{padding-left:16px;margin:4px 0;}
.bubble.bot li{margin:2px 0;}
.bubble.bot blockquote{
  border-left:3px solid var(--g3);padding-left:10px;
  color:var(--tx2);font-style:italic;margin:4px 0;
}
.bubble.bot a{color:var(--t1);}
.meta{
  display:flex;gap:7px;align-items:center;
  font-size:.63rem;color:var(--tx4);margin-top:5px;flex-wrap:wrap;
}
.msg-row.user .meta{justify-content:flex-end;}
.meta-btn{
  background:none;border:none;color:var(--tx4);
  cursor:pointer;font-size:.7rem;padding:2px 6px;
  border-radius:4px;transition:all .15s;
}
.meta-btn:hover{background:var(--glow);color:var(--g1);}
.provider-tag{
  background:rgba(34,197,94,.08);border:1px solid var(--bdr);
  padding:1px 6px;border-radius:999px;font-size:.6rem;color:var(--t1);
}
/* Typing */
.typing-row{display:flex;gap:9px;align-items:flex-end;}
.typing-bubble{
  background:var(--bg3);border:1px solid var(--bdr);
  border-radius:18px;border-bottom-left-radius:4px;
  padding:13px 16px;
}
.dots{display:flex;gap:4px;}
.dots span{
  width:7px;height:7px;background:var(--g1);
  border-radius:50%;animation:bop 1.3s infinite;
}
.dots span:nth-child(2){animation-delay:.18s;}
.dots span:nth-child(3){animation-delay:.36s;}
@keyframes bop{
  0%,60%,100%{transform:translateY(0);opacity:.4;}
  30%{transform:translateY(-7px);opacity:1;}
}
/* ════════ INPUT AREA ════════ */
.input-area{
  flex-shrink:0; padding:12px 14px;
  background:rgba(6,12,6,.93);backdrop-filter:blur(20px);
  border-top:1px solid var(--bdr);
}
.input-box{
  display:flex;gap:8px;align-items:flex-end;
  background:var(--bg3);border:1px solid var(--bdr);
  border-radius:var(--r-xl);padding:8px 8px 8px 14px;
  transition:border-color .2s;
}
.input-box:focus-within{
  border-color:var(--bdrs);
  box-shadow:0 0 0 3px rgba(34,197,94,.07);
}
#inp{
  flex:1;background:none;border:none;outline:none;
  color:var(--tx0);font-family:var(--font);font-size:.88rem;
  resize:none;max-height:130px;line-height:1.55;padding:3px 0;
}
#inp::placeholder{color:var(--tx4);}
.send-btn{
  width:38px;height:38px;border-radius:11px;border:none;
  background:var(--grad1);color:#fff;cursor:pointer;
  font-size:.95rem;display:flex;align-items:center;justify-content:center;
  transition:all .2s;flex-shrink:0;
  box-shadow:0 3px 12px rgba(22,163,74,.35);
}
.send-btn:hover{transform:translateY(-1px);box-shadow:0 5px 18px rgba(22,163,74,.45);}
.send-btn:active{transform:translateY(0);}
.send-btn:disabled{opacity:.45;cursor:not-allowed;transform:none;}
.inp-footer{
  display:flex;justify-content:space-between;align-items:center;
  margin-top:7px;padding:0 4px;
}
.inp-hint{font-size:.63rem;color:var(--tx4);}
.char-cnt{font-size:.63rem;color:var(--tx4);}
.char-cnt span{color:var(--g1);font-weight:600;}
/* ════════ TOAST ════════ */
.toast{
  position:fixed;bottom:80px;left:50%;
  transform:translateX(-50%) translateY(14px);
  background:rgba(22,163,74,.92);color:#fff;
  padding:7px 18px;border-radius:999px;font-size:.78rem;
  opacity:0;pointer-events:none;z-index:999;
  transition:all .28s;backdrop-filter:blur(10px);
  border:1px solid rgba(255,255,255,.15);
}
.toast.show{opacity:1;transform:translateX(-50%) translateY(0);}
.toast.error{background:rgba(239,68,68,.9);}
/* ════════ FOOTER ════════ */
.footer{
  flex-shrink:0; text-align:center; padding:5px;
  font-size:.62rem;color:var(--tx4);
  background:var(--bg0); border-top:1px solid rgba(34,197,94,.05);
}
.footer a{color:var(--t1);text-decoration:none;}
.footer a:hover{text-decoration:underline;}
/* ════════ MODAL ════════ */
.modal-backdrop{
  position:fixed;inset:0;z-index:200;
  background:rgba(0,0,0,.75);backdrop-filter:blur(6px);
  display:none;align-items:center;justify-content:center;
}
.modal-backdrop.open{display:flex;}
.modal{
  background:var(--bg2);border:1px solid var(--bdr);
  border-radius:var(--r-xl);padding:24px;width:min(480px,94vw);
  max-height:85vh;overflow-y:auto;
  box-shadow:var(--shadow);
}
.modal-title{
  font-size:1rem;font-weight:800;color:var(--g1);
  padding-bottom:12px;border-bottom:1px solid var(--bdr);margin-bottom:14px;
}
.modal-close{
  float:right;background:none;border:none;
  color:var(--tx2);font-size:1.2rem;cursor:pointer;
  padding:0 4px;transition:color .15s;
}
.modal-close:hover{color:var(--red);}
/* ════════ RESPONSIVE ════════ */
@media(max-width:640px){
  .sidebar.open,.settings-panel.open{
    position:absolute;top:60px;bottom:0;z-index:50;
    height:calc(100dvh - 60px);
  }
  .bubble-wrap{max-width:88%;}
  .nav-info .nav-sub{display:none;}
}
</style>
</head>
<body>

<div class="toast" id="toast"></div>

<!-- ══ NAV ══ -->
<nav class="nav">
  <div class="nav-brand">
    <button class="icon-btn" id="sbToggle" title="Sidebar">☰</button>
    <div class="nav-logo">P</div>
    <div class="nav-info">
      <div class="nav-title">Preksha AI</div>
      <div class="nav-sub" id="navSub">Gemini · ESP32</div>
    </div>
  </div>
  <div class="nav-right">
    <div class="pill" id="statusPill"><div class="dot"></div><span>Online</span></div>
    <button class="icon-btn" id="settingsBtn" title="Settings ⚙">⚙</button>
    <button class="icon-btn" id="clearBtn"    title="Clear Chat">🗑</button>
    <button class="icon-btn" id="exportBtn"   title="Export Chat">⬇</button>
  </div>
</nav>

<!-- ══ LAYOUT ══ -->
<div class="layout">

<!-- ══ LEFT SIDEBAR ══ -->
<aside class="sidebar" id="sidebar">
<div class="sb-inner">

  <div class="sb-sec">
    <div class="sb-lbl">📊 Live Stats</div>
    <div class="stat-grid">
      <div class="stat-card"><div class="stat-val" id="st-msgs">0</div><div class="stat-lbl">Messages</div></div>
      <div class="stat-card"><div class="stat-val" id="st-up">0s</div><div class="stat-lbl">Uptime</div></div>
      <div class="stat-card"><div class="stat-val" id="st-temp">--°C</div><div class="stat-lbl">ESP Temp</div></div>
      <div class="stat-card"><div class="stat-val" id="st-heap">--</div><div class="stat-lbl">Free Heap</div></div>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="sb-lbl">🤖 AI Provider</div>
    <div class="prov-grid" id="provGrid">
      <div class="prov-btn active" data-p="gemini">
        <span class="prov-icon">🌐</span><span class="prov-name">Gemini</span>
      </div>
      <div class="prov-btn" data-p="groq">
        <span class="prov-icon">⚡</span><span class="prov-name">Groq</span>
      </div>
      <div class="prov-btn" data-p="openrouter">
        <span class="prov-icon">🔀</span><span class="prov-name">OpenRouter</span>
      </div>
      <div class="prov-btn" data-p="custom">
        <span class="prov-icon">🔧</span><span class="prov-name">Custom</span>
      </div>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="sb-lbl">🗣 Response Tone</div>
    <div class="tone-grid" id="toneGrid">
      <button class="tone-btn active" data-t="default">Default</button>
      <button class="tone-btn" data-t="formal">Formal</button>
      <button class="tone-btn" data-t="casual">Casual</button>
      <button class="tone-btn" data-t="brief">Brief</button>
      <button class="tone-btn" data-t="teacher">Teacher</button>
      <button class="tone-btn" data-t="hinglish">Hinglish</button>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="range-row">
      <span class="range-lbl">Max Tokens</span>
      <span class="range-val" id="tokVal">400</span>
    </div>
    <input type="range" id="tokSlider" min="50" max="1000" step="50" value="400"
      oninput="document.getElementById('tokVal').textContent=this.value"/>
    <div class="range-row" style="margin-top:10px">
      <span class="range-lbl">Temperature</span>
      <span class="range-val" id="tempVal">0.7</span>
    </div>
    <input type="range" id="tempSlider" min="0" max="1" step="0.05" value="0.70"
      oninput="document.getElementById('tempVal').textContent=parseFloat(this.value).toFixed(2)"/>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="toggle-row">
      <div class="toggle-info">
        <div class="t-title">🧠 Memory</div>
        <div class="t-sub">Remember conversation</div>
      </div>
      <label class="toggle">
        <input type="checkbox" id="memToggle" checked/>
        <span class="toggle-slider"></span>
      </label>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="credits">
    <div class="cred-avatar">PK</div>
    <div class="cred-name">Pratik Khatri</div>
    <div class="cred-role">Chief Technology Officer</div>
    <div class="cred-org">Preksha Academy</div>
    <div class="cred-chips">
      <span class="cred-chip">✦ CTO</span>
      <span class="cred-chip">Mirzapur, UP</span>
      <span class="cred-chip">ISO Certified</span>
    </div>
    <a class="cred-link" href="https://preksha.tech" target="_blank">🌐 preksha.tech ↗</a>
  </div>

</div>
</aside>

<!-- ══ CHAT MAIN ══ -->
<main class="chat-main">
  <div id="chat">
    <!-- Welcome Card -->
    <div class="welcome" id="welcomeCard">
      <div class="wl-icon">🎓</div>
      <div class="wl-title">Preksha AI — SmartChat v3</div>
      <div class="wl-sub">
        Multi-provider AI · ESP32 powered · Preksha Academy<br/>
        Switch providers, tune settings, and chat in any tone!
      </div>
      <div class="chips">
        <div class="chip" onclick="chipSend(this)">What courses are at Preksha?</div>
        <div class="chip" onclick="chipSend(this)">How do I learn Python fast?</div>
        <div class="chip" onclick="chipSend(this)">Explain Machine Learning</div>
        <div class="chip" onclick="chipSend(this)">Write a Python hello world</div>
        <div class="chip" onclick="chipSend(this)">Career advice for IT jobs</div>
        <div class="chip" onclick="chipSend(this)">Joke sunao 😄</div>
      </div>
    </div>
  </div>

  <!-- INPUT -->
  <div class="input-area">
    <div class="input-box">
      <textarea id="inp" rows="1"
        placeholder="Ask Preksha AI anything..."
        onkeydown="handleKey(event)"
        oninput="autoGrow(this);updateCC()"
        maxlength="600"></textarea>
      <button class="send-btn" id="sendBtn" onclick="sendMsg()" title="Send">➤</button>
    </div>
    <div class="inp-footer">
      <span class="inp-hint">Enter ↵ send · Shift+Enter new line</span>
      <span class="char-cnt"><span id="cc">0</span>/600</span>
    </div>
  </div>

  <div class="footer">
    Built with ❤ by <strong>Pratik Khatri</strong> · CTO ·
    <a href="https://preksha.tech" target="_blank">Preksha Academy</a> ·
    ESP32 SmartChat v3
  </div>
</main>

<!-- ══ RIGHT SETTINGS PANEL ══ -->
<aside class="settings-panel" id="settingsPanel">
<div class="sp-inner">
  <div class="sp-title">⚙ Settings &amp; API Keys
    <button class="icon-btn" style="margin-left:auto" onclick="closeSettings()">✕</button>
  </div>

  <div class="sb-sec">
    <div class="sb-lbl">🌐 WiFi Credentials</div>
    <div class="form-group">
      <label class="form-label">WiFi SSID</label>
      <input class="form-input" id="wSSID" type="text" placeholder="Your WiFi Name"/>
    </div>
    <div class="form-group">
      <label class="form-label">WiFi Password</label>
      <input class="form-input" id="wPass" type="password" placeholder="WiFi Password"/>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="sb-lbl">🔑 API Keys</div>
    <div class="form-group">
      <label class="form-label">🌐 Google Gemini API Key</label>
      <input class="form-input" id="gemKey" type="password" placeholder="AIzaSy..."/>
    </div>
    <div class="form-group">
      <label class="form-label">⚡ Groq API Key</label>
      <input class="form-input" id="groqKey" type="password" placeholder="gsk_..."/>
    </div>
    <div class="form-group">
      <label class="form-label">🔀 OpenRouter API Key</label>
      <input class="form-input" id="orKey" type="password" placeholder="sk-or-..."/>
    </div>
    <div class="form-group">
      <label class="form-label">🔧 Custom API Key</label>
      <input class="form-input" id="custKey" type="password" placeholder="sk-..."/>
    </div>
    <div class="form-group">
      <label class="form-label">🔧 Custom API URL</label>
      <input class="form-input" id="custUrl" type="text" placeholder="https://api.openai.com/v1/chat/completions"/>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="sb-lbl">🤖 Model Selection</div>
    <div class="form-group">
      <label class="form-label">Gemini Model</label>
      <select class="form-select" id="gemModel">
        <option value="gemini-2.5-flash-lite">Gemini 2.5 Flash Lite ⚡</option>
        <option value="gemini-2.0-flash">Gemini 2.0 Flash 🚀</option>
        <option value="gemini-1.5-pro">Gemini 1.5 Pro 🧠</option>
        <option value="gemini-1.5-flash">Gemini 1.5 Flash</option>
      </select>
    </div>
    <div class="form-group">
      <label class="form-label">Groq Model</label>
      <select class="form-select" id="groqModel">
        <option value="llama-3.3-70b-versatile">Llama 3.3 70B Versatile 🦙</option>
        <option value="llama-3.1-8b-instant">Llama 3.1 8B Instant ⚡</option>
        <option value="meta-llama/llama-4-scout-17b-16e-instruct">Llama 4 Scout 17B 🆕</option>
        <option value="qwen/qwen3-32b">Qwen3 32B 🧠</option>
        <option value="openai/gpt-oss-120b">GPT OSS 120B 🤖</option>
        <option value="groq/compound">Groq Compound 🔬</option>
      </select>
    </div>
    <div class="form-group">
      <label class="form-label">OpenRouter Model</label>
      <select class="form-select" id="orModel">
        <option value="meta-llama/llama-4-scout">Llama 4 Scout (Free)</option>
        <option value="google/gemini-2.0-flash-exp:free">Gemini 2.0 Flash (Free)</option>
        <option value="mistralai/mistral-7b-instruct:free">Mistral 7B (Free)</option>
        <option value="deepseek/deepseek-r1:free">DeepSeek R1 (Free)</option>
        <option value="anthropic/claude-3.5-sonnet">Claude 3.5 Sonnet</option>
        <option value="openai/gpt-4o">GPT-4o</option>
      </select>
    </div>
  </div>

  <hr class="sb-div"/>

  <div class="sb-sec">
    <div class="sb-lbl">📝 System Prompt</div>
    <div class="form-group">
      <label class="form-label">Customize AI persona</label>
      <textarea class="form-textarea" id="sysPrompt"
        placeholder="You are a helpful assistant..."></textarea>
    </div>
  </div>

  <hr class="sb-div"/>

  <button class="save-btn" onclick="saveSettings()">💾 Save & Apply All Settings</button>
  <div style="margin-top:8px;">
    <button class="save-btn" style="background:rgba(239,68,68,.2);color:#f87171;border:1px solid rgba(239,68,68,.3);box-shadow:none;"
      onclick="factoryReset()">🔄 Factory Reset</button>
  </div>

</div>
</aside>

</div><!-- /layout -->

<!-- ══ CONFIRM MODAL ══ -->
<div class="modal-backdrop" id="confirmModal">
  <div class="modal">
    <div class="modal-title">
      <button class="modal-close" onclick="closeModal()">✕</button>
      ⚠ Confirm Action
    </div>
    <p id="confirmMsg" style="font-size:.85rem;color:var(--tx2);margin-bottom:18px;"></p>
    <div style="display:flex;gap:10px;">
      <button class="save-btn" id="confirmOk"
        style="flex:1;background:rgba(239,68,68,.2);color:#f87171;border:1px solid rgba(239,68,68,.3);box-shadow:none;">
        Confirm
      </button>
      <button class="save-btn" style="flex:1" onclick="closeModal()">Cancel</button>
    </div>
  </div>
</div>

<script>
// ══════════════════════════════════════════
//  STATE
// ══════════════════════════════════════════
let msgCount = 0;
let chatLog  = [];          // { role, text, time, provider }
let currentProvider = 'gemini';
let sidebarOpen  = false;
let settingsOpen = false;
let isSending    = false;

// ══════════════════════════════════════════
//  INIT — fetch config from ESP32 on load
// ══════════════════════════════════════════
window.addEventListener('DOMContentLoaded', async () => {
  await fetchConfig();
  startStatPoller();
});

async function fetchConfig() {
  try {
    const r = await fetch('/config');
    if (!r.ok) return;
    const d = await r.json();
    applyConfig(d);
  } catch(e) { console.warn('Config fetch:', e); }
}

function applyConfig(d) {
  // Provider buttons
  currentProvider = d.provider || 'gemini';
  setProviderUI(currentProvider);
  updateNavSub();

  // Sidebar sliders
  if (d.maxTokens) {
    document.getElementById('tokSlider').value = d.maxTokens;
    document.getElementById('tokVal').textContent = d.maxTokens;
  }
  if (d.temperature !== undefined) {
    document.getElementById('tempSlider').value = d.temperature;
    document.getElementById('tempVal').textContent = parseFloat(d.temperature).toFixed(2);
  }
  if (d.tone) setToneUI(d.tone);
  if (d.memoryEnabled !== undefined)
    document.getElementById('memToggle').checked = d.memoryEnabled;

  // Settings panel fields
  const set = (id, val) => { const el = document.getElementById(id); if (el && val) el.value = val; };
  set('wSSID',     d.wSSID);
  set('gemKey',    d.gemKey);
  set('groqKey',   d.groqKey);
  set('orKey',     d.orKey);
  set('custKey',   d.custKey);
  set('custUrl',   d.custUrl);
  set('gemModel',  d.gemModel);
  set('groqModel', d.groqModel);
  set('orModel',   d.orModel);
  set('sysPrompt', d.sysPrompt);
}

// ══════════════════════════════════════════
//  PROVIDER UI
// ══════════════════════════════════════════
document.getElementById('provGrid').addEventListener('click', e => {
  const btn = e.target.closest('.prov-btn');
  if (!btn) return;
  currentProvider = btn.dataset.p;
  setProviderUI(currentProvider);
  updateNavSub();
  sendQuick('/setprovider?p=' + currentProvider);
});

function setProviderUI(p) {
  document.querySelectorAll('.prov-btn').forEach(b => {
    b.classList.toggle('active', b.dataset.p === p);
  });
}

function updateNavSub() {
  const labels = {gemini:'Google Gemini',groq:'Groq LPU ⚡',openrouter:'OpenRouter 🔀',custom:'Custom API'};
  document.getElementById('navSub').textContent = (labels[currentProvider]||'AI') + ' · ESP32';
}

// ══════════════════════════════════════════
//  TONE UI
// ══════════════════════════════════════════
document.getElementById('toneGrid').addEventListener('click', e => {
  const btn = e.target.closest('.tone-btn');
  if (!btn) return;
  setToneUI(btn.dataset.t);
  sendQuick('/settone?t=' + btn.dataset.t);
});
function setToneUI(t) {
  document.querySelectorAll('.tone-btn').forEach(b =>
    b.classList.toggle('active', b.dataset.t === t));
}

// ══════════════════════════════════════════
//  SIDEBAR / SETTINGS PANEL
// ══════════════════════════════════════════
document.getElementById('sbToggle').addEventListener('click', () => {
  sidebarOpen = !sidebarOpen;
  document.getElementById('sidebar').classList.toggle('open', sidebarOpen);
});
document.getElementById('settingsBtn').addEventListener('click', () => {
  settingsOpen = !settingsOpen;
  document.getElementById('settingsPanel').classList.toggle('open', settingsOpen);
});
function closeSettings() {
  settingsOpen = false;
  document.getElementById('settingsPanel').classList.remove('open');
}

// ══════════════════════════════════════════
//  SAVE SETTINGS → POST /saveconfig
// ══════════════════════════════════════════
async function saveSettings() {
  const payload = {
    provider:  currentProvider,
    gemKey:    document.getElementById('gemKey').value.trim(),
    groqKey:   document.getElementById('groqKey').value.trim(),
    orKey:     document.getElementById('orKey').value.trim(),
    custKey:   document.getElementById('custKey').value.trim(),
    custUrl:   document.getElementById('custUrl').value.trim(),
    gemModel:  document.getElementById('gemModel').value,
    groqModel: document.getElementById('groqModel').value,
    orModel:   document.getElementById('orModel').value,
    sysPrompt: document.getElementById('sysPrompt').value.trim(),
    maxTokens: parseInt(document.getElementById('tokSlider').value),
    temperature: parseFloat(document.getElementById('tempSlider').value),
    tone:      getActiveTone(),
    memory:    document.getElementById('memToggle').checked,
    wSSID:     document.getElementById('wSSID').value.trim(),
    wPass:     document.getElementById('wPass').value.trim(),
  };
  try {
    const r = await fetch('/saveconfig', {
      method: 'POST',
      headers: {'Content-Type':'application/json'},
      body: JSON.stringify(payload)
    });
    const txt = await r.text();
    showToast('✓ ' + txt);
    closeSettings();
    updateNavSub();
  } catch(e) { showToast('✘ Save failed: ' + e.message, true); }
}

function getActiveTone() {
  const active = document.querySelector('.tone-btn.active');
  return active ? active.dataset.t : 'default';
}

// ══════════════════════════════════════════
//  SEND MESSAGE
// ══════════════════════════════════════════
async function sendMsg() {
  if (isSending) return;
  const inp = document.getElementById('inp');
  const msg = inp.value.trim();
  if (!msg) return;

  isSending = true;
  document.getElementById('sendBtn').disabled = true;

  addMessage(msg, 'user');
  inp.value = ''; inp.style.height = 'auto'; updateCC();
  msgCount++; document.getElementById('st-msgs').textContent = msgCount;

  const typing = addTyping();

  const tokens = document.getElementById('tokSlider').value;
  const tone   = getActiveTone();
  const mem    = document.getElementById('memToggle').checked;

  try {
    const url = `/ask?question=${encodeURIComponent(msg)}&tokens=${tokens}&tone=${tone}&memory=${mem}`;
    const res  = await fetch(url, {signal: AbortSignal.timeout(25000)});
    if (!res.ok) throw new Error('HTTP ' + res.status);
    const text = await res.text();
    typing.remove();
    addMessage(text, 'bot');
  } catch(e) {
    typing.remove();
    addMessage('⚠️ Error: ' + e.message, 'bot', true);
  } finally {
    isSending = false;
    document.getElementById('sendBtn').disabled = false;
    document.getElementById('inp').focus();
  }
}

function chipSend(el) {
  document.getElementById('inp').value = el.textContent.trim().replace(/[😄]/g,'').trim();
  sendMsg();
}

function handleKey(e) {
  if (e.key === 'Enter' && !e.shiftKey) { e.preventDefault(); sendMsg(); }
}

// ══════════════════════════════════════════
//  ADD MESSAGE  (with Markdown renderer)
// ══════════════════════════════════════════
function addMessage(text, role, isError = false) {
  const chat = document.getElementById('chat');

  const row = document.createElement('div');
  row.className = `msg-row ${role}`;

  const av = document.createElement('div');
  av.className = `av ${role}`;
  av.textContent = role === 'bot' ? 'P' : 'U';

  const wrap = document.createElement('div');
  wrap.className = 'bubble-wrap';

  const bubble = document.createElement('div');
  bubble.className = `bubble ${role}` + (isError ? ' error' : '');

  if (role === 'bot') {
    bubble.innerHTML = renderMarkdown(text);
  } else {
    bubble.textContent = text;
  }

  const meta = document.createElement('div');
  meta.className = 'meta';
  const time = new Date().toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'});
  meta.innerHTML = `<span>${time}</span>`;

  if (role === 'bot') {
    const provTag = document.createElement('span');
    provTag.className = 'provider-tag';
    provTag.textContent = currentProvider;
    meta.appendChild(provTag);

    const copyBtn = document.createElement('button');
    copyBtn.className = 'meta-btn';
    copyBtn.textContent = '⧉ Copy';
    copyBtn.onclick = () => {
      navigator.clipboard.writeText(text).then(() => showToast('✓ Copied!'));
    };
    meta.appendChild(copyBtn);

    const speakBtn = document.createElement('button');
    speakBtn.className = 'meta-btn';
    speakBtn.textContent = '🔊';
    speakBtn.title = 'Read aloud';
    speakBtn.onclick = () => speakText(text);
    meta.appendChild(speakBtn);
  }

  wrap.appendChild(bubble);
  wrap.appendChild(meta);

  if (role === 'bot') {
    row.appendChild(av);
    row.appendChild(wrap);
  } else {
    row.appendChild(wrap);
    row.appendChild(av);
  }

  chat.appendChild(row);
  chat.scrollTop = chat.scrollHeight;

  // Store in log
  chatLog.push({role, text, time, provider: currentProvider});
  return row;
}

// ══════════════════════════════════════════
//  MINIMAL MARKDOWN RENDERER
// ══════════════════════════════════════════
function renderMarkdown(raw) {
  let s = raw
    // code blocks
    .replace(/```(\w*)\n?([\s\S]*?)```/g, (_,lang,code) =>
      `<pre><code class="lang-${lang||'text'}">${escH(code.trim())}</code></pre>`)
    // inline code
    .replace(/`([^`]+)`/g, (_,c) => `<code>${escH(c)}</code>`)
    // bold
    .replace(/\*\*([^*]+)\*\*/g, '<strong>$1</strong>')
    // italic
    .replace(/\*([^*]+)\*/g,   '<em>$1</em>')
    // h1-h3
    .replace(/^### (.+)$/gm, '<h3>$1</h3>')
    .replace(/^## (.+)$/gm,  '<h2>$1</h2>')
    .replace(/^# (.+)$/gm,   '<h1>$1</h1>')
    // blockquote
    .replace(/^> (.+)$/gm, '<blockquote>$1</blockquote>')
    // unordered list items
    .replace(/^[\-\*] (.+)$/gm, '<li>$1</li>')
    .replace(/(<li>.*<\/li>)/s, '<ul>$1</ul>')
    // numbered list
    .replace(/^\d+\. (.+)$/gm, '<li>$1</li>')
    // horizontal rule
    .replace(/^---$/gm, '<hr style="border-color:var(--bdr);margin:6px 0"/>')
    // links
    .replace(/\[([^\]]+)\]\(([^)]+)\)/g, '<a href="$2" target="_blank">$1</a>')
    // line breaks
    .replace(/\n{2,}/g, '<br/><br/>')
    .replace(/\n/g, '<br/>');
  return s;
}
function escH(s) {
  return s.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');
}

// ══════════════════════════════════════════
//  TYPING INDICATOR
// ══════════════════════════════════════════
function addTyping() {
  const chat = document.getElementById('chat');
  const row  = document.createElement('div');
  row.className = 'typing-row';
  row.innerHTML = `
    <div class="av bot">P</div>
    <div class="typing-bubble"><div class="dots">
      <span></span><span></span><span></span>
    </div></div>`;
  chat.appendChild(row);
  chat.scrollTop = chat.scrollHeight;
  return row;
}

// ══════════════════════════════════════════
//  TEXT-TO-SPEECH
// ══════════════════════════════════════════
function speakText(text) {
  if (!window.speechSynthesis) { showToast('TTS not supported', true); return; }
  window.speechSynthesis.cancel();
  const utt = new SpeechSynthesisUtterance(text.replace(/<[^>]+>/g,''));
  utt.rate  = 1.0; utt.pitch = 1.0;
  window.speechSynthesis.speak(utt);
}

// ══════════════════════════════════════════
//  CLEAR CHAT
// ══════════════════════════════════════════
document.getElementById('clearBtn').addEventListener('click', () => {
  showConfirm('Clear all messages and reset conversation memory?', async () => {
    const chat = document.getElementById('chat');
    while (chat.children.length > 1) chat.removeChild(chat.lastChild);
    chatLog = []; msgCount = 0;
    document.getElementById('st-msgs').textContent = '0';
    await fetch('/clear');
    showToast('✓ Chat cleared');
  });
});

// ══════════════════════════════════════════
//  EXPORT CHAT
// ══════════════════════════════════════════
document.getElementById('exportBtn').addEventListener('click', () => {
  if (!chatLog.length) { showToast('No messages to export', true); return; }
  let md = `# Preksha AI Chat Export\n`;
  md += `**Date:** ${new Date().toLocaleString()}\n`;
  md += `**Provider:** ${currentProvider}\n\n---\n\n`;
  chatLog.forEach(m => {
    md += `**${m.role === 'user' ? '👤 You' : '🤖 Preksha AI'}** _(${m.time})_\n\n`;
    md += m.text + '\n\n---\n\n';
  });
  const blob = new Blob([md], {type:'text/markdown'});
  const a    = document.createElement('a');
  a.href     = URL.createObjectURL(blob);
  a.download = `preksha-ai-chat-${Date.now()}.md`;
  a.click();
  showToast('✓ Chat exported!');
});

// ══════════════════════════════════════════
//  LIVE STATS POLLER
// ══════════════════════════════════════════
function startStatPoller() {
  setInterval(async () => {
    try {
      const r = await fetch('/stats');
      if (!r.ok) return;
      const d = await r.json();
      document.getElementById('st-up').textContent   = fmtUptime(d.uptime||0);
      document.getElementById('st-temp').textContent = (d.temp||0) + '°C';
      document.getElementById('st-heap').textContent = fmtBytes(d.freeHeap||0);
    } catch(_){}
  }, 3500);
}
function fmtUptime(s) {
  if (s < 60)   return s + 's';
  if (s < 3600) return Math.floor(s/60) + 'm' + (s%60) + 's';
  return Math.floor(s/3600) + 'h' + Math.floor((s%3600)/60) + 'm';
}
function fmtBytes(b) {
  if (b > 1024*1024) return (b/1024/1024).toFixed(1)+'MB';
  if (b > 1024)      return (b/1024).toFixed(1)+'KB';
  return b+'B';
}

// ══════════════════════════════════════════
//  UTILITIES
// ══════════════════════════════════════════
function autoGrow(el) {
  el.style.height = 'auto';
  el.style.height = Math.min(el.scrollHeight, 130) + 'px';
}
function updateCC() {
  document.getElementById('cc').textContent =
    document.getElementById('inp').value.length;
}
async function sendQuick(url) {
  try { await fetch(url); } catch(_){}
}
function showToast(msg, isErr = false) {
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.className   = 'toast show' + (isErr ? ' error' : '');
  setTimeout(() => t.className = 'toast', 2800);
}
// Confirm modal
let _confirmCb = null;
function showConfirm(msg, cb) {
  document.getElementById('confirmMsg').textContent = msg;
  _confirmCb = cb;
  document.getElementById('confirmModal').classList.add('open');
  document.getElementById('confirmOk').onclick = () => { closeModal(); cb(); };
}
function closeModal() {
  document.getElementById('confirmModal').classList.remove('open');
}
async function factoryReset() {
  showConfirm('Factory reset will erase ALL saved settings from ESP32 flash. Are you sure?',
    async () => {
      await fetch('/factoryreset');
      showToast('✓ Reset done. Restarting ESP32...');
      setTimeout(() => location.reload(), 3000);
    });
}
</script>
</body>
</html>
)HTMLEOF";

// ─────────────────────────────────────────────────────────────────────
//  HTTP ROUTE HANDLERS
// ─────────────────────────────────────────────────────────────────────

void handleRoot() {
  server.send(200, "text/html", index_html);
}

void handleAsk() {
  if (!server.hasArg("question")) {
    server.send(400, "text/plain", "Missing question");
    return;
  }
  String question = server.arg("question");

  // Allow live overrides from UI sliders (don't save to NVS)
  if (server.hasArg("tokens"))  cfg.maxTokens   = constrain(server.arg("tokens").toInt(), 50, 1000);
  if (server.hasArg("tone"))    cfg.tone         = server.arg("tone");
  if (server.hasArg("memory"))  cfg.memoryEnabled = server.arg("memory") == "true";

  Serial.println("\n───────────────────────────");
  Serial.println("Provider : " + cfg.provider);
  Serial.println("Q        : " + question.substring(0, 100));

  String answer = askAI(question);

  Serial.println("A        : " + answer.substring(0, 120) + "...");
  server.send(200, "text/plain; charset=utf-8", answer);
}

void handleStats() {
  unsigned long up = (millis() - bootTime) / 1000;
  float chipTemp   = 0;
  #ifdef CONFIG_IDF_TARGET_ESP32
    extern float temperatureRead();
    chipTemp = temperatureRead();
  #endif
  String json = "{\"uptime\":"     + String(up)                    +
                ",\"temp\":"       + String((int)chipTemp)          +
                ",\"freeHeap\":"   + String(ESP.getFreeHeap())      +
                ",\"questions\":"  + String(totalQuestions)         +
                ",\"provider\":\"" + cfg.provider + "\""            +
                ",\"model\":\""    + (cfg.provider=="groq" ? cfg.groqModel :
                                      cfg.provider=="openrouter" ? cfg.openrouterModel :
                                      cfg.geminiModel) + "\"}";
  server.send(200, "application/json", json);
}

void handleGetConfig() {
  // Return sanitized config (keys masked for display)
  String json = "{";
  json += "\"provider\":\""    + cfg.provider             + "\",";
  json += "\"gemKey\":\""      + (cfg.geminiKey.length() > 6     ? cfg.geminiKey.substring(0,6)+"***" : "") + "\",";
  json += "\"groqKey\":\""     + (cfg.groqKey.length() > 6       ? cfg.groqKey.substring(0,6)+"***"   : "") + "\",";
  json += "\"orKey\":\""       + (cfg.openrouterKey.length() > 6 ? cfg.openrouterKey.substring(0,6)+"***" : "") + "\",";
  json += "\"custKey\":\""     + (cfg.customKey.length() > 6     ? cfg.customKey.substring(0,6)+"***" : "") + "\",";
  json += "\"custUrl\":\""     + jsonEscape(cfg.customUrl)       + "\",";
  json += "\"gemModel\":\""    + cfg.geminiModel                 + "\",";
  json += "\"groqModel\":\""   + cfg.groqModel                   + "\",";
  json += "\"orModel\":\""     + cfg.openrouterModel             + "\",";
  json += "\"sysPrompt\":\""   + jsonEscape(cfg.systemPrompt)    + "\",";
  json += "\"maxTokens\":"     + String(cfg.maxTokens)           + ",";
  json += "\"temperature\":"   + String(cfg.temperature, 2)      + ",";
  json += "\"tone\":\""        + cfg.tone                        + "\",";
  json += "\"memoryEnabled\":" + String(cfg.memoryEnabled?"true":"false") + ",";
  json += "\"wSSID\":\""       + jsonEscape(cfg.wifiSSID)        + "\"";
  json += "}";
  server.send(200, "application/json", json);
}

void handleSaveConfig() {
  if (!server.hasArg("plain")) { server.send(400, "text/plain", "No body"); return; }
  String body = server.arg("plain");
  DynamicJsonDocument doc(4096);
  auto err = deserializeJson(doc, body);
  if (err) { server.send(400, "text/plain", "Bad JSON"); return; }

  // Only update if key is non-empty and not masked
  auto setIfNew = [&](const char* key, String& target) {
    if (doc.containsKey(key)) {
      String v = doc[key].as<String>();
      if (v.length() && !v.endsWith("***")) target = v;
    }
  };
  auto setAlways = [&](const char* key, String& target) {
    if (doc.containsKey(key)) target = doc[key].as<String>();
  };

  setAlways("provider",    cfg.provider);
  setIfNew ("gemKey",      cfg.geminiKey);
  setIfNew ("groqKey",     cfg.groqKey);
  setIfNew ("orKey",       cfg.openrouterKey);
  setIfNew ("custKey",     cfg.customKey);
  setAlways("custUrl",     cfg.customUrl);
  setAlways("gemModel",    cfg.geminiModel);
  setAlways("groqModel",   cfg.groqModel);
  setAlways("orModel",     cfg.openrouterModel);
  setAlways("sysPrompt",   cfg.systemPrompt);
  setAlways("tone",        cfg.tone);
  if (doc.containsKey("maxTokens"))   cfg.maxTokens    = constrain((int)doc["maxTokens"], 50, 1000);
  if (doc.containsKey("temperature")) cfg.temperature  = constrain((float)doc["temperature"], 0.0f, 1.0f);
  if (doc.containsKey("memory"))      cfg.memoryEnabled= (bool)doc["memory"];

  bool wifiChanged = false;
  if (doc.containsKey("wSSID") && doc["wSSID"].as<String>().length()) {
    String newSSID = doc["wSSID"].as<String>();
    String newPass = doc.containsKey("wPass") ? doc["wPass"].as<String>() : cfg.wifiPass;
    if (newSSID != cfg.wifiSSID || newPass != cfg.wifiPass) {
      cfg.wifiSSID = newSSID;
      if (newPass.length()) cfg.wifiPass = newPass;
      wifiChanged = true;
    }
  }

  saveConfig();
  Serial.println("✔ Config saved. Provider: " + cfg.provider);

  if (wifiChanged) {
    server.send(200, "text/plain", "Settings saved! WiFi changed — reconnecting in 3s...");
    delay(3000);
    WiFi.disconnect();
    WiFi.begin(cfg.wifiSSID.c_str(), cfg.wifiPass.c_str());
  } else {
    server.send(200, "text/plain", "Settings saved successfully!");
  }
}

void handleSetProvider() {
  if (server.hasArg("p")) {
    cfg.provider = server.arg("p");
    saveConfig();
  }
  server.send(200, "text/plain", "ok");
}

void handleSetTone() {
  if (server.hasArg("t")) { cfg.tone = server.arg("t"); }
  server.send(200, "text/plain", "ok");
}

void handleClear() {
  clearHistory();
  server.send(200, "text/plain", "ok");
}

void handleFactoryReset() {
  prefs.begin(NVS_NAMESPACE, false);
  prefs.clear();
  prefs.end();
  server.send(200, "text/plain", "Factory reset done");
  delay(1500);
  ESP.restart();
}

void handleNotFound() {
  server.send(404, "text/plain", "404 Not Found");
}

// ─────────────────────────────────────────────────────────────────────
//  SETUP
// ─────────────────────────────────────────────────────────────────────
void setup() {
  delay(500);
  Serial.begin(115200);
  Serial.println();
  Serial.println(F("╔══════════════════════════════════════════════╗"));
  Serial.println(F("║  PREKSHA AI — ESP32 SMART CHAT  v3.0         ║"));
  Serial.println(F("║  Pratik Khatri · CTO · Preksha Academy       ║"));
  Serial.println(F("║  Multi-Provider: Gemini|Groq|OpenRouter|Custom║"));
  Serial.println(F("╚══════════════════════════════════════════════╝"));

  loadConfig();
  Serial.println("Loaded config. Provider: " + cfg.provider);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(200);
  WiFi.begin(cfg.wifiSSID.c_str(), cfg.wifiPass.c_str());

  Serial.print("Connecting to: "); Serial.println(cfg.wifiSSID);
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(1000); Serial.print("."); tries++;
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    bootTime = millis();
    Serial.println("✔ WiFi Connected!");
    Serial.print("  IP      : "); Serial.println(WiFi.localIP());
    Serial.print("  RSSI    : "); Serial.print(WiFi.RSSI()); Serial.println(" dBm");
    Serial.print("  Free RAM: "); Serial.print(ESP.getFreeHeap()); Serial.println(" bytes");

    server.on("/",             handleRoot);
    server.on("/ask",          handleAsk);
    server.on("/stats",        handleStats);
    server.on("/config",       handleGetConfig);
    server.on("/saveconfig",   HTTP_POST, handleSaveConfig);
    server.on("/setprovider",  handleSetProvider);
    server.on("/settone",      handleSetTone);
    server.on("/clear",        handleClear);
    server.on("/factoryreset", handleFactoryReset);
    server.onNotFound(handleNotFound);
    server.begin();

    Serial.println();
    Serial.println("  ✔ Web Server started!");
    Serial.print("  Open → http://");
    Serial.println(WiFi.localIP());
    Serial.println("  ✔ Ready to chat! 🎓\n");
  } else {
    Serial.println("✘ WiFi FAILED. Check SSID/password in code or Settings Panel.");
    Serial.print("  Status: "); Serial.println(WiFi.status());
  }
}

// ─────────────────────────────────────────────────────────────────────
//  LOOP
// ─────────────────────────────────────────────────────────────────────
void loop() {
  server.handleClient();
  delay(2);
}
