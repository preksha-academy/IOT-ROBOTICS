/*
 * ================================================
 *   SMART DUSTBIN - Revised Full Project
 *   Arduino Uno R3
 *   IR Sensor     → Hand Detection (Lid Trigger)
 *   HC-SR04       → Garbage Level Detection
 *   SG90 Servo    → Lid Open/Close
 *   Active Buzzer → Bin Full Alert
 * ================================================
 */

#include <Servo.h>

// ==============================
//        PIN DEFINITIONS
// ==============================
#define IR_PIN      6    // IR Sensor Output pin
#define TRIG_PIN    4    // Ultrasonic Trigger
#define ECHO_PIN    5    // Ultrasonic Echo
#define SERVO_PIN   9    // Servo Motor Signal
#define BUZZER_PIN  8    // Active Buzzer

// ==============================
//       CONFIGURATION
// ==============================
#define BIN_FULL_DISTANCE   10    // cm - if garbage is within 10cm = FULL
#define LID_OPEN_ANGLE      90    // degrees - servo open position
#define LID_CLOSED_ANGLE     0    // degrees - servo closed position
#define LID_OPEN_DELAY    3000    // ms - lid stays open for 3 seconds

// ==============================
//        GLOBAL OBJECTS
// ==============================
Servo lidServo;

// ==============================
//   FUNCTION: getDistance()
//   Returns distance in cm
//   using HC-SR04
// ==============================
long getDistance() {
  // Clear the trigger
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  // Send 10-microsecond HIGH pulse
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // Read echo duration (30ms timeout)
  long duration = pulseIn(ECHO_PIN, HIGH, 30000);

  // Convert to distance in cm
  // Speed of sound = 0.034 cm/μs, divide by 2 for round trip
  long distance = duration * 0.034 / 2;

  return distance;
}

// ==============================
//   FUNCTION: openLid()
// ==============================
void openLid() {
  lidServo.write(LID_OPEN_ANGLE);
  Serial.println(">>> Lid OPENED");
}

// ==============================
//   FUNCTION: closeLid()
// ==============================
void closeLid() {
  lidServo.write(LID_CLOSED_ANGLE);
  Serial.println(">>> Lid CLOSED");
}

// ==============================
//   FUNCTION: alertBinFull()
//   Beeps buzzer 3 times
// ==============================
void alertBinFull() {
  Serial.println("!!! BIN IS FULL - Alert!");
  for (int i = 0; i < 3; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(400);
    digitalWrite(BUZZER_PIN, LOW);
    delay(200);
  }
}

// ==============================
//   FUNCTION: showFillLevel()
//   Prints fill % to Serial
// ==============================
void showFillLevel(long distance) {
  // Assume bin internal height = 30 cm (adjust as per your bin)
  int binHeight = 30;
  int filled = binHeight - distance;
  if (filled < 0) filled = 0;
  int percent = (filled * 100) / binHeight;

  Serial.print("Fill Level: ");
  Serial.print(percent);
  Serial.print("% | Distance from lid: ");
  Serial.print(distance);
  Serial.println(" cm");
}

// ==============================
//           SETUP
// ==============================
void setup() {
  Serial.begin(9600);

  // IR Sensor pin
  pinMode(IR_PIN, INPUT);

  // Ultrasonic sensor pins
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // Buzzer pin
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);  // Buzzer OFF initially

  // Servo setup - start with lid closed
  lidServo.attach(SERVO_PIN);
  closeLid();

  Serial.println("================================");
  Serial.println("   Smart Dustbin System Ready  ");
  Serial.println("================================");
  delay(1000);
}

// ==============================
//          MAIN LOOP
// ==============================
void loop() {

  // --- Step 1: Read IR Sensor ---
  int irValue = digitalRead(IR_PIN);
  // LOW  = Object/Hand detected
  // HIGH = No object

  // --- Step 2: Read Ultrasonic Sensor (Garbage Level) ---
  long garbageDistance = getDistance();

  // --- Step 3: Print fill level info ---
  showFillLevel(garbageDistance);

  // --- Step 4: Check if Bin is FULL ---
  if (garbageDistance > 0 && garbageDistance <= BIN_FULL_DISTANCE) {
    Serial.println("STATUS: BIN FULL");
    alertBinFull();   // Beep the buzzer
    delay(2000);      // Wait 2 seconds before re-checking
    return;           // Skip lid opening - bin is full!
  }

  // --- Step 5: Check if Hand is Detected (IR Sensor) ---
  if (irValue == LOW) {
    Serial.println("STATUS: Hand Detected - Opening Lid");
    openLid();
    delay(LID_OPEN_DELAY);    // Keep open for 3 seconds
    closeLid();
    delay(500);               // Small debounce pause
  } else {
    Serial.println("STATUS: Waiting...");
  }

  delay(150);  // Polling delay
}
