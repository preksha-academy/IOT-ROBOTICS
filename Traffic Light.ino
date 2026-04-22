// ============================================
//   Smart Traffic Light with Manual Override
//   Auto cycle + 3 push button overrides
// ============================================

// --- Pin Definitions ---
const int RED_PIN    = 2;
const int YELLOW_PIN = 3;
const int GREEN_PIN  = 4;

const int BTN_RED    = 5;  // Force RED
const int BTN_YELLOW = 6;  // Force YELLOW
const int BTN_GREEN  = 7;  // Force GREEN

// --- Timing (ms) ---
const unsigned long RED_TIME    = 5000;
const unsigned long YELLOW_TIME = 2000;
const unsigned long GREEN_TIME  = 5000;

// --- State Machine ---
enum TrafficState { STATE_RED, STATE_YELLOW, STATE_GREEN };
TrafficState currentState    = STATE_RED;
TrafficState overrideState   = STATE_RED;

unsigned long stateStartTime = 0;
bool manualOverride          = false;

// -----------------------------------------------
void setup() {
  pinMode(RED_PIN,    OUTPUT);
  pinMode(YELLOW_PIN, OUTPUT);
  pinMode(GREEN_PIN,  OUTPUT);

  // Internal pull-up: pin reads LOW when button pressed
  pinMode(BTN_RED,    INPUT_PULLUP);
  pinMode(BTN_YELLOW, INPUT_PULLUP);
  pinMode(BTN_GREEN,  INPUT_PULLUP);

  Serial.begin(9600);
  Serial.println("Traffic Light Started.");

  setLight(STATE_RED);
  stateStartTime = millis();
}

// -----------------------------------------------
void loop() {
  bool btnRed    = (digitalRead(BTN_RED)    == LOW);
  bool btnYellow = (digitalRead(BTN_YELLOW) == LOW);
  bool btnGreen  = (digitalRead(BTN_GREEN)  == LOW);

  // --- Manual Override Check ---
  if (btnRed || btnYellow || btnGreen) {
    manualOverride = true;

    if (btnRed) {
      if (currentState != STATE_RED) {
        setLight(STATE_RED);
        Serial.println("[OVERRIDE] RED forced ON");
      }
    } else if (btnGreen) {
      if (currentState != STATE_GREEN) {
        setLight(STATE_GREEN);
        Serial.println("[OVERRIDE] GREEN forced ON");
      }
    } else if (btnYellow) {
      if (currentState != STATE_YELLOW) {
        setLight(STATE_YELLOW);
        Serial.println("[OVERRIDE] YELLOW forced ON");
      }
    }

    // While any button is held, skip auto cycle
    return;
  }

  // --- Resume Auto Cycle after button release ---
  if (manualOverride) {
    manualOverride = false;
    stateStartTime = millis(); // Reset timer on resume
    Serial.println("[AUTO] Resuming auto cycle...");
  }

  // --- Automatic Cycle Logic ---
  unsigned long elapsed = millis() - stateStartTime;

  switch (currentState) {
    case STATE_RED:
      if (elapsed >= RED_TIME) {
        setLight(STATE_GREEN);
        stateStartTime = millis();
        Serial.println("[AUTO] GREEN");
      }
      break;

    case STATE_GREEN:
      if (elapsed >= GREEN_TIME) {
        setLight(STATE_YELLOW);
        stateStartTime = millis();
        Serial.println("[AUTO] YELLOW");
      }
      break;

    case STATE_YELLOW:
      if (elapsed >= YELLOW_TIME) {
        setLight(STATE_RED);
        stateStartTime = millis();
        Serial.println("[AUTO] RED");
      }
      break;
  }
}

// -----------------------------------------------
// Helper: Turn on only the requested light
void setLight(TrafficState state) {
  currentState = state;
  digitalWrite(RED_PIN,    LOW);
  digitalWrite(YELLOW_PIN, LOW);
  digitalWrite(GREEN_PIN,  LOW);

  switch (state) {
    case STATE_RED:    digitalWrite(RED_PIN,    HIGH); break;
    case STATE_YELLOW: digitalWrite(YELLOW_PIN, HIGH); break;
    case STATE_GREEN:  digitalWrite(GREEN_PIN,  HIGH); break;
  }
}
