#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>

// ── LCD & Storage ────────────────────────────────────────────
LiquidCrystal_I2C lcd(0x27, 16, 2);
Preferences prefs;

// ── Buttons ──────────────────────────────────────────────────
#define BTN_JUMP  18
#define BTN_START 19

// ── Screen ───────────────────────────────────────────────────
#define SCREEN_W   16
#define DINO_COL    1

// ── Jump ─────────────────────────────────────────────────────
#define MAX_JUMPS       2      // double jump allowed
#define JUMP_DURATION   5      // ticks upar rahega

// ── Obstacles ────────────────────────────────────────────────
#define MAX_OBS    3
// obsType: 0=cactus, 1=bird, 2=double cactus(boss)

// ── Custom Char Indexes ──────────────────────────────────────
#define CH_DINO_A   0   // running frame A
#define CH_DINO_B   1   // running frame B
#define CH_CACTUS   2
#define CH_BIRD     3
#define CH_GROUND   4
#define CH_HEART    5
#define CH_DCACTUS  6   // double/boss cactus
#define CH_DINO_AIR 7   // dino jumping

// ════════════════════════════════════════════════════════════
// CUSTOM CHARACTERS
// ════════════════════════════════════════════════════════════

// Dino running — frame A (left leg forward)
byte dino_a[8] = {
  0b00110,
  0b00111,
  0b00110,
  0b01110,
  0b11110,
  0b01100,
  0b01001,
  0b10000
};

// Dino running — frame B (right leg forward)
byte dino_b[8] = {
  0b00110,
  0b00111,
  0b00110,
  0b01110,
  0b11110,
  0b01100,
  0b00110,
  0b00101
};

// Dino jumping — legs tucked
byte dino_air[8] = {
  0b00110,
  0b00111,
  0b10110,
  0b11110,
  0b01110,
  0b00111,
  0b00010,
  0b00000
};

// Cactus (normal)
byte cactus_c[8] = {
  0b00100,
  0b10101,
  0b10111,
  0b11100,
  0b10100,
  0b00100,
  0b00111,
  0b00100
};

// Bird
byte bird_c[8] = {
  0b00000,
  0b01010,
  0b11111,
  0b11111,
  0b01110,
  0b00000,
  0b00000,
  0b00000
};

// Ground tile (scrolling)
byte ground_c[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b10101,
  0b11111,
  0b01010
};

// Heart (lives)
byte heart_c[8] = {
  0b00000,
  0b01010,
  0b11111,
  0b11111,
  0b01110,
  0b00100,
  0b00000,
  0b00000
};

// Double/Boss cactus
byte dcactus_c[8] = {
  0b10100,
  0b10101,
  0b11111,
  0b11111,
  0b10101,
  0b00101,
  0b11111,
  0b00100
};

// ════════════════════════════════════════════════════════════
// GAME STATE
// ════════════════════════════════════════════════════════════
bool  gameStarted  = false;
bool  gameOver     = false;

// Dino
bool  dinoInAir    = false;
int   jumpCount    = 0;
int   jumpTick     = 0;
int   animFrame    = 0;     // 0 or 1, running animation
int   animTick     = 0;     // counter for animation swap

// Obstacles
int   obsX[MAX_OBS];
int   obsType[MAX_OBS];
bool  obsActive[MAX_OBS];

// Score / Lives / Combo
int   score        = 0;
int   hiScore      = 0;
int   lives        = 3;
int   combo        = 0;
int   level        = 1;
int   lastLevel    = 1;

// Speed
unsigned long gameSpeed  = 220;
unsigned long lastTick   = 0;

// Ground scroll offset
int   groundOffset = 0;

// Night mode
bool  nightMode    = false;

// Difficulty (0=Easy, 1=Medium, 2=Hard)
int   difficulty   = 1;
#define DIFF_EASY   0
#define DIFF_MED    1
#define DIFF_HARD   2

// Invincibility frames after hit (so 3 lives feel fair)
int   invincTicks  = 0;
#define INVINC_DURATION 8

// Button states
bool  lastJump  = false;
bool  lastStart = false;

// ════════════════════════════════════════════════════════════
// HI SCORE — Preferences (survives restart)
// ════════════════════════════════════════════════════════════
void loadHiScore() {
  prefs.begin("dino", false);
  hiScore = prefs.getInt("hi", 0);
  prefs.end();
}

void saveHiScore() {
  prefs.begin("dino", false);
  prefs.putInt("hi", hiScore);
  prefs.end();
}

// ════════════════════════════════════════════════════════════
// OBSTACLE HELPERS
// ════════════════════════════════════════════════════════════
void spawnObs(int i, int startX) {
  obsX[i]      = startX;
  obsActive[i] = true;
  int r = random(10);
  if (level >= 3 && r < 2) {
    obsType[i] = 2;          // boss double cactus — level 3+ pe
  } else if (r < 4) {
    obsType[i] = 1;          // bird
  } else {
    obsType[i] = 0;          // normal cactus
  }
}

// ════════════════════════════════════════════════════════════
// INIT GAME
// ════════════════════════════════════════════════════════════
void initGame() {
  gameOver    = false;
  dinoInAir   = false;
  jumpCount   = 0;
  jumpTick    = 0;
  animFrame   = 0;
  animTick    = 0;
  score       = 0;
  combo       = 0;
  level       = 1;
  lastLevel   = 1;
  groundOffset= 0;
  nightMode   = false;
  invincTicks = 0;
  lives       = (difficulty == DIFF_EASY) ? 5 :
                (difficulty == DIFF_MED)  ? 3 : 1;

  gameSpeed   = (difficulty == DIFF_EASY) ? 260 :
                (difficulty == DIFF_MED)  ? 220 : 180;

  randomSeed(micros());

  // Spawn obstacles — staggered
  for (int i = 0; i < MAX_OBS; i++) {
    spawnObs(i, SCREEN_W + i * 8);
  }

  lastTick = millis();
  lcd.clear();
}

// ════════════════════════════════════════════════════════════
// DRAW FRAME
// ════════════════════════════════════════════════════════════
void drawFrame() {

  // ── Row 0: Air row — saaf karo ─────────────────────────
  for (int i = 0; i < SCREEN_W; i++) {
    lcd.setCursor(i, 0);
    lcd.print(' ');
  }

  // ── Row 1: Scrolling ground ────────────────────────────
  for (int i = 0; i < SCREEN_W; i++) {
    // Night mode mein alternate pattern
    int gpos = (i + groundOffset) % 4;
    lcd.setCursor(i, 1);
    if (nightMode) {
      // Night: sparse ground
      lcd.print(gpos == 0 ? '_' : ' ');
    } else {
      lcd.write(CH_GROUND);
    }
  }

  // ── Obstacles draw ─────────────────────────────────────
  for (int i = 0; i < MAX_OBS; i++) {
    if (!obsActive[i]) continue;
    int ox = obsX[i];
    if (ox < 0 || ox >= SCREEN_W) continue;

    if (obsType[i] == 0) {
      // Normal cactus — row 1
      lcd.setCursor(ox, 1);
      lcd.write(CH_CACTUS);
    } else if (obsType[i] == 1) {
      // Bird — row 0
      lcd.setCursor(ox, 0);
      lcd.write(CH_BIRD);
    } else {
      // Boss double cactus — row 1 (taller char)
      lcd.setCursor(ox, 1);
      lcd.write(CH_DCACTUS);
    }
  }

  // ── Dino draw ──────────────────────────────────────────
  if (dinoInAir) {
    lcd.setCursor(DINO_COL, 0);
    // Invincible hone par blink karo
    if (invincTicks > 0 && (invincTicks % 2 == 0)) {
      lcd.print(' ');
    } else {
      lcd.write(CH_DINO_AIR);
    }
    lcd.setCursor(DINO_COL, 1);
    lcd.write(CH_GROUND);  // ground wapas
  } else {
    lcd.setCursor(DINO_COL, 0);
    lcd.print(' ');
    lcd.setCursor(DINO_COL, 1);
    // Invincible blink
    if (invincTicks > 0 && (invincTicks % 2 == 0)) {
      lcd.write(CH_GROUND);
    } else {
      // Running animation frames alternate
      lcd.write(animFrame == 0 ? CH_DINO_A : CH_DINO_B);
    }
  }

  // ── Lives — top left ───────────────────────────────────
  // Max 3 hearts show karo
  int showLives = min(lives, 3);
  for (int i = 0; i < showLives; i++) {
    lcd.setCursor(i + 3, 0);
    lcd.write(CH_HEART);
  }
  // Empty hearts
  for (int i = showLives; i < 3; i++) {
    lcd.setCursor(i + 3, 0);
    lcd.print(' ');
  }

  // ── Score — right side ─────────────────────────────────
  lcd.setCursor(13, 0);
  if      (score < 10)  { lcd.print("  "); lcd.print(score); }
  else if (score < 100) { lcd.print(' ');  lcd.print(score); }
  else                  { lcd.print(score); }
}

// ════════════════════════════════════════════════════════════
// COLLISION
// ════════════════════════════════════════════════════════════
bool checkCollision() {
  if (invincTicks > 0) return false;  // invincible hai abhi
  for (int i = 0; i < MAX_OBS; i++) {
    if (!obsActive[i])        continue;
    if (obsX[i] != DINO_COL)  continue;
    // Cactus ya boss — ground pe dino se crash
    if ((obsType[i] == 0 || obsType[i] == 2) && !dinoInAir) return true;
    // Bird — air mein dino se crash
    if (obsType[i] == 1 && dinoInAir) return true;
  }
  return false;
}

// ════════════════════════════════════════════════════════════
// LEVEL UP FLASH
// ════════════════════════════════════════════════════════════
void levelUpFlash() {
  lcd.clear();
  lcd.setCursor(2, 0);
  lcd.print("* LEVEL  UP! *");
  lcd.setCursor(3, 1);
  lcd.print("Level: ");
  lcd.print(level);
  delay(1200);
  lcd.clear();
}

// ════════════════════════════════════════════════════════════
// DIFFICULTY SELECT SCREEN
// ════════════════════════════════════════════════════════════
void showDifficultyScreen() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Difficulty:");
  lcd.setCursor(0, 1);

  if      (difficulty == DIFF_EASY) lcd.print("> Easy  Med  Hard");
  else if (difficulty == DIFF_MED)  lcd.print("  Easy >Med  Hard");
  else                              lcd.print("  Easy  Med >Hard");
}

// ════════════════════════════════════════════════════════════
// START SCREEN
// ════════════════════════════════════════════════════════════
// Phase 0: Title, Phase 1: Difficulty select
int startPhase = 0;

void showStartScreen() {
  startPhase = 0;
  difficulty = DIFF_MED;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.write(CH_DINO_A);
  lcd.print(" DINO  JUMP! ");
  lcd.write(CH_DINO_B);
  lcd.setCursor(0, 1);
  lcd.print(" 18=Jump 19=Start");
}

// ════════════════════════════════════════════════════════════
// GAME OVER
// ════════════════════════════════════════════════════════════
void showGameOver() {
  if (score > hiScore) {
    hiScore = score;
    saveHiScore();
    lcd.clear();
    lcd.setCursor(1, 0);
    lcd.print("NEW HI SCORE!!!");
    lcd.setCursor(3, 1);
    lcd.print("Score: ");
    lcd.print(score);
    delay(2500);
  }
  lcd.clear();
  lcd.setCursor(1, 0);
  lcd.print("GAME  OVER!");
  lcd.setCursor(0, 1);
  lcd.print("S:");
  lcd.print(score);
  lcd.print(" HI:");
  lcd.print(hiScore);
  delay(3000);
  gameStarted = false;
  showStartScreen();
}

// ════════════════════════════════════════════════════════════
// SETUP
// ════════════════════════════════════════════════════════════
void setup() {
  pinMode(BTN_JUMP,  INPUT_PULLUP);
  pinMode(BTN_START, INPUT_PULLUP);

  lcd.init();
  lcd.backlight();

  lcd.createChar(CH_DINO_A,   dino_a);
  lcd.createChar(CH_DINO_B,   dino_b);
  lcd.createChar(CH_CACTUS,   cactus_c);
  lcd.createChar(CH_BIRD,     bird_c);
  lcd.createChar(CH_GROUND,   ground_c);
  lcd.createChar(CH_HEART,    heart_c);
  lcd.createChar(CH_DCACTUS,  dcactus_c);
  lcd.createChar(CH_DINO_AIR, dino_air);

  loadHiScore();
  showStartScreen();
}

// ════════════════════════════════════════════════════════════
// MAIN LOOP
// ════════════════════════════════════════════════════════════
void loop() {
  bool jumpNow  = (digitalRead(BTN_JUMP)  == LOW);
  bool startNow = (digitalRead(BTN_START) == LOW);

  // ════════════════════════════════════════════════════════
  // START / DIFFICULTY SCREEN
  // ════════════════════════════════════════════════════════
  if (!gameStarted) {

    if (startPhase == 0) {
      // Title screen — koi bhi button dabao toh difficulty pe jao
      if ((jumpNow && !lastJump) || (startNow && !lastStart)) {
        startPhase = 1;
        showDifficultyScreen();
        delay(200);
      }
    }
    else if (startPhase == 1) {
      // Difficulty screen
      // BTN_JUMP = cycle difficulty
      if (jumpNow && !lastJump) {
        difficulty = (difficulty + 1) % 3;
        showDifficultyScreen();
        delay(150);
      }
      // BTN_START = confirm aur start
      if (startNow && !lastStart) {
        delay(150);
        gameStarted = true;
        initGame();
      }
    }

    lastJump  = jumpNow;
    lastStart = startNow;
    return;
  }

  // ════════════════════════════════════════════════════════
  // JUMP INPUT — edge detect
  // ════════════════════════════════════════════════════════
  if (jumpNow && !lastJump) {
    if (jumpCount < MAX_JUMPS) {
      dinoInAir = true;
      jumpTick  = 0;
      jumpCount++;
    }
  }
  lastJump  = jumpNow;
  lastStart = startNow;

  // ════════════════════════════════════════════════════════
  // GAME TICK
  // ════════════════════════════════════════════════════════
  if (millis() - lastTick >= gameSpeed) {
    lastTick = millis();

    // ── Invincibility countdown ──────────────────────────
    if (invincTicks > 0) invincTicks--;

    // ── Jump tick ────────────────────────────────────────
    if (dinoInAir) {
      jumpTick++;
      if (jumpTick >= JUMP_DURATION) {
        dinoInAir  = false;
        jumpTick   = 0;
        jumpCount  = 0;   // reset — ab phir se jump allowed
      }
    }

    // ── Running animation ────────────────────────────────
    if (!dinoInAir) {
      animTick++;
      if (animTick >= 3) {
        animTick  = 0;
        animFrame = 1 - animFrame;  // 0 <-> 1 toggle
      }
    }

    // ── Ground scroll ────────────────────────────────────
    groundOffset = (groundOffset + 1) % 4;

    // ── Move obstacles ───────────────────────────────────
    for (int i = 0; i < MAX_OBS; i++) {
      if (!obsActive[i]) continue;
      obsX[i]--;

      if (obsX[i] < 0) {
        // Obstacle cross ho gaya — score + combo
        combo++;
        score++;

        // Combo bonus
        if (combo >= 5) {
          score++;    // bonus point
        }

        // Level check — har 10 score pe level up
        level = (score / 10) + 1;
        if (level != lastLevel) {
          lastLevel = level;
          // Night mode toggle har even level pe
          nightMode = (level % 2 == 0);
          levelUpFlash();
          // Speed jump on level up
          gameSpeed = max(100UL, gameSpeed - 15UL);
          lcd.clear();
        }

        // Respawn — random gap (difficulty ke hisaab se)
        int minGap = (difficulty == DIFF_EASY) ? 6 :
                     (difficulty == DIFF_MED)  ? 4 : 3;
        int maxGap = (difficulty == DIFF_EASY) ? 10 :
                     (difficulty == DIFF_MED)  ? 8  : 6;
        spawnObs(i, SCREEN_W + random(minGap, maxGap));

        // Speed gradual increase
        gameSpeed = max(100UL, gameSpeed - 3UL);
      }
    }

    // ── Collision check ──────────────────────────────────
    if (checkCollision()) {
      lives--;
      combo = 0;   // combo reset on hit

      if (lives <= 0) {
        // Game over
        if (score > hiScore) hiScore = score;
        showGameOver();
        return;
      } else {
        // Life lost — invincibility frames do
        invincTicks = INVINC_DURATION;
        // Brief flash
        lcd.clear();
        lcd.setCursor(3, 0);
        lcd.print("OUCH! -1 Life");
        lcd.setCursor(3, 1);
        lcd.print("Lives left: ");
        lcd.print(lives);
        delay(800);
        lcd.clear();
      }
    }

    // ── Draw ─────────────────────────────────────────────
    drawFrame();
  }
}
