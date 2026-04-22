#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ── LCD Setup ────────────────────────────────────────────────
LiquidCrystal_I2C lcd(0x27, 16, 2); // blank ho toh 0x3F try karo

// ── Buttons ──────────────────────────────────────────────────
#define BTN_LEFT  18
#define BTN_RIGHT 19

// ── Grid ─────────────────────────────────────────────────────
#define GRID_W  16
#define GRID_H  4
#define MAX_LEN 64

// ── Directions ───────────────────────────────────────────────
#define DIR_RIGHT 0
#define DIR_DOWN  1
#define DIR_LEFT  2
#define DIR_UP    3

// ── Cell Types ───────────────────────────────────────────────
#define EMPTY 0
#define SNAKE 1
#define APPLE 2

// ── Global Variables ─────────────────────────────────────────
uint8_t grid[GRID_W][GRID_H];
int snakeX[MAX_LEN], snakeY[MAX_LEN];
int snakeLen;
int headX, headY;
int appleX, appleY;
int dir;              // ✅ 'direction' ki jagah 'dir' — conflict avoid
bool gameOver;
bool gameStarted;
int score;
unsigned long gameSpeed;
unsigned long lastTick;

// ── Previous button states (edge detection) ──────────────────
bool lastLeft  = false;
bool lastRight = false;

// ════════════════════════════════════════════════════════════
// CUSTOM CHARACTERS — Patla Saanp
// ════════════════════════════════════════════════════════════

byte ch_topSnake[8] = {
  0b00100,
  0b00100,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000
};

byte ch_botSnake[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00100,
  0b00100
};

byte ch_bothSnake[8] = {
  0b00100,
  0b00100,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00100,
  0b00100
};

byte ch_topApple[8] = {
  0b00000,
  0b01110,
  0b01110,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000
};

byte ch_botApple[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b00000,
  0b01110,
  0b01110,
  0b00000
};

byte ch_topAppleBotSnake[8] = {
  0b00000,
  0b01110,
  0b01110,
  0b00000,
  0b00000,
  0b00000,
  0b00100,
  0b00100
};

byte ch_topSnakeBotApple[8] = {
  0b00100,
  0b00100,
  0b00000,
  0b00000,
  0b00000,
  0b01110,
  0b01110,
  0b00000
};

byte ch_bothApple[8] = {
  0b00000,
  0b01110,
  0b01110,
  0b00000,
  0b00000,
  0b01110,
  0b01110,
  0b00000
};

// ── Character Lookup ─────────────────────────────────────────
char getChar(int top, int bot) {
  if (top == 0 && bot == 0) return ' ';
  if (top == 1 && bot == 0) return (char)0;
  if (top == 0 && bot == 1) return (char)1;
  if (top == 1 && bot == 1) return (char)2;
  if (top == 2 && bot == 0) return (char)3;
  if (top == 0 && bot == 2) return (char)4;
  if (top == 2 && bot == 1) return (char)5;
  if (top == 1 && bot == 2) return (char)6;
  if (top == 2 && bot == 2) return (char)7;
  return ' ';
}

// ── Place Apple ──────────────────────────────────────────────
void placeApple() {
  int ax, ay;
  int tries = 0;
  do {
    ax = random(GRID_W);
    ay = random(GRID_H);
    tries++;
    if (tries > 200) return;
  } while (grid[ax][ay] != EMPTY);
  appleX = ax;
  appleY = ay;
  grid[ax][ay] = APPLE;
}

// ── Render Grid ──────────────────────────────────────────────
void renderGrid() {
  for (int col = 0; col < GRID_W; col++) {
    lcd.setCursor(col, 0);
    lcd.print(getChar(grid[col][0], grid[col][1]));
    lcd.setCursor(col, 1);
    lcd.print(getChar(grid[col][2], grid[col][3]));
  }
}

// ── Init Game ────────────────────────────────────────────────
void initGame() {
  memset(grid, EMPTY, sizeof(grid));
  snakeLen  = 3;
  dir       = DIR_RIGHT;
  gameOver  = false;
  score     = 0;
  gameSpeed = 550;
  lastTick  = millis();

  for (int i = 0; i < snakeLen; i++) {
    snakeX[i] = snakeLen - 1 - i;
    snakeY[i] = 2;
    grid[snakeX[i]][snakeY[i]] = SNAKE;
  }
  headX = snakeX[0];
  headY = snakeY[0];

  randomSeed(micros());
  placeApple();
  lcd.clear();
  renderGrid();
}

// ── Move Snake ───────────────────────────────────────────────
void moveSnake() {
  int nx = headX;
  int ny = headY;

  if      (dir == DIR_RIGHT) nx++;
  else if (dir == DIR_LEFT)  nx--;
  else if (dir == DIR_DOWN)  ny++;
  else if (dir == DIR_UP)    ny--;

  // ✅ Wrap around — wall se nahi marega
  nx = (nx + GRID_W) % GRID_W;
  ny = (ny + GRID_H) % GRID_H;

  // Self collision
  if (grid[nx][ny] == SNAKE) {
    gameOver = true;
    return;
  }

  bool ate = (grid[nx][ny] == APPLE);

  if (!ate) {
    int tx = snakeX[snakeLen - 1];
    int ty = snakeY[snakeLen - 1];
    grid[tx][ty] = EMPTY;
    for (int i = snakeLen - 1; i > 0; i--) {
      snakeX[i] = snakeX[i - 1];
      snakeY[i] = snakeY[i - 1];
    }
  } else {
    if (snakeLen < MAX_LEN) snakeLen++;
    for (int i = snakeLen - 1; i > 0; i--) {
      snakeX[i] = snakeX[i - 1];
      snakeY[i] = snakeY[i - 1];
    }
    score++;
    gameSpeed = max(200UL, gameSpeed - 15UL);
  }

  snakeX[0] = nx;
  snakeY[0] = ny;
  headX = nx;
  headY = ny;
  grid[nx][ny] = SNAKE;

  if (ate) placeApple();
}

// ── Screens ──────────────────────────────────────────────────
void showStartScreen() {
  lcd.clear();
  lcd.setCursor(2, 0);
  lcd.print("SNAKE GAME!");
  lcd.setCursor(1, 1);
  lcd.print("Press any btn");
}

void showGameOver() {
  lcd.clear();
  lcd.setCursor(2, 0);
  lcd.print("GAME  OVER!");
  lcd.setCursor(2, 1);
  lcd.print("Score: ");
  lcd.print(score);
  delay(3000);
  gameStarted = false;
  showStartScreen();
}

// ── Setup ────────────────────────────────────────────────────
void setup() {
  pinMode(BTN_LEFT,  INPUT_PULLUP);
  pinMode(BTN_RIGHT, INPUT_PULLUP);

  lcd.init();
  lcd.backlight();

  // Custom characters load karo
  lcd.createChar(0, ch_topSnake);
  lcd.createChar(1, ch_botSnake);
  lcd.createChar(2, ch_bothSnake);
  lcd.createChar(3, ch_topApple);
  lcd.createChar(4, ch_botApple);
  lcd.createChar(5, ch_topAppleBotSnake);
  lcd.createChar(6, ch_topSnakeBotApple);
  lcd.createChar(7, ch_bothApple);

  gameStarted = false;
  showStartScreen();
}

// ── Loop ─────────────────────────────────────────────────────
void loop() {
  bool leftNow  = (digitalRead(BTN_LEFT)  == LOW);
  bool rightNow = (digitalRead(BTN_RIGHT) == LOW);

  // ── Start screen ───────────────────────────────────────────
  if (!gameStarted) {
    if ((leftNow && !lastLeft) || (rightNow && !lastRight)) {
      delay(200);
      gameStarted = true;
      initGame();
    }
    lastLeft  = leftNow;
    lastRight = rightNow;
    return;
  }

  // ── ✅ Edge detection — sirf press par turn, hold par nahi ─
  if (leftNow && !lastLeft) {
    dir = (dir + 3) % 4;   // Anti-clockwise turn
  }
  if (rightNow && !lastRight) {
    dir = (dir + 1) % 4;   // Clockwise turn
  }

  lastLeft  = leftNow;
  lastRight = rightNow;

  // ── Game tick ──────────────────────────────────────────────
  if (millis() - lastTick >= gameSpeed) {
    lastTick = millis();
    moveSnake();
    if (gameOver) {
      showGameOver();
      return;
    }
    renderGrid();
  }
}
