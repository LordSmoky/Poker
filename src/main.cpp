#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>

// Универсальная WiFi библиотека
#if defined(ESP32)
  #include <WiFi.h>
#elif defined(ESP8266)
  #include <ESP8266WiFi.h>
#else
  #error "Платформа не поддерживается!"
#endif

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDR 0x3C
#define MAX_PLAYERS 4
#define POCKET_CARDS 2
#define COMMUNITY_CARDS 5
#define DECK_SIZE 52
#define SMALL_BLIND 10
#define BIG_BLIND 20
#define ACTION_TIMEOUT 30000

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
WiFiServer server(80);

// Перечисления и структуры
enum Suit { HEARTS, DIAMONDS, CLUBS, SPADES };
enum Rank { TWO, THREE, FOUR, FIVE, SIX, SEVEN, EIGHT, NINE, TEN, JACK, QUEEN, KING, ACE };
enum GameState { WAITING, PREFLOP, FLOP, TURN, RIVER, SHOWDOWN };
enum HandRank { HIGH_CARD, ONE_PAIR, TWO_PAIR, THREE_OF_A_KIND, STRAIGHT, FLUSH, FULL_HOUSE, FOUR_OF_A_KIND, STRAIGHT_FLUSH, ROYAL_FLUSH };

struct Card {
  Suit suit;
  Rank rank;
  bool operator==(const Card& o) const { 
    return suit == o.suit && rank == o.rank; 
  }
};

struct Player {
  int chips = 1000;
  int currentBet = 0;
  bool folded = false;
  Card hand[POCKET_CARDS];
};

// Глобальное состояние игры
Card deck[DECK_SIZE];
Card community[COMMUNITY_CARDS];
Player players[MAX_PLAYERS];
bool activePlayers[MAX_PLAYERS] = {false};
GameState gameState = WAITING;
unsigned long lastActionTime = 0;
int pot = 0;
int currentBet = 0;
int dealerPos = 0;
int currentPlayer = 0;
int numPlayers = 0;
int revealedCards = 0;

// Прототипы функций
void initDisplay();
void initWiFi();
void buildDeck();
void fisherYatesShuffle();
void dealCards();
void postBlinds();
String rankStr(Rank r);
String suitStr(Suit s);
void drawCard(int x, int y, Card c, bool hidden = false);
void updateDisplay();
HandRank evaluateHand(int playerIndex);
void handleAction(int action, int amount = 0);
String generateHTML(int playerId = -1);
void handleClient(WiFiClient& client);
void gameLoop();

void setup() {
  Serial.begin(115200);
  initDisplay();
  initWiFi();
  randomSeed(analogRead(0));
}

void loop() {
  WiFiClient client = server.available();
  if (client) {
    handleClient(client);
    client.stop();
  }
  gameLoop();
  delay(10);
}

// Инициализация дисплея
void initDisplay() {
  if(!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("Ошибка OLED");
    while(true);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Инициализация...");
  display.display();
}

// Инициализация WiFi
void initWiFi() {
  const char* ssid = "PokerTable";
  const char* pass = "esp32poker";
  
  WiFi.softAP(ssid, pass);
  server.begin();
  
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("WiFi точка доступа:");
  display.println(ssid);
  display.print("IP: ");
  display.println(WiFi.softAPIP());
  display.display();
  delay(2000);
}

// Создание колоды
void buildDeck() {
  int i = 0;
  for(int s = HEARTS; s <= SPADES; s++) {
    for(int r = TWO; r <= ACE; r++) {
      deck[i++] = {static_cast<Suit>(s), static_cast<Rank>(r)};
    }
  }
}

// Тасовка колоды (алгоритм Фишера-Йейтса)
void fisherYatesShuffle() {
  for(int i = DECK_SIZE-1; i > 0; i--) {
    int j = random(i+1);
    Card temp = deck[i];
    deck[i] = deck[j];
    deck[j] = temp;
  }
}

// Раздача карт
void dealCards() {
  int idx = 0;
  
  // Сдача карт игрокам
  for(int p = 0; p < MAX_PLAYERS; p++) {
    if(activePlayers[p]) {
      players[p].hand[0] = deck[idx++];
      players[p].hand[1] = deck[idx++];
    }
  }
  
  // Сдача общих карт
  for(int i = 0; i < COMMUNITY_CARDS; i++) {
    community[i] = deck[idx++];
  }
}

// Размещение блайндов
void postBlinds() {
  int sb = (dealerPos + 1) % MAX_PLAYERS;
  int bb = (dealerPos + 2) % MAX_PLAYERS;
  
  // Поиск активных игроков для блайндов
  while (!activePlayers[sb]) sb = (sb + 1) % MAX_PLAYERS;
  while (!activePlayers[bb] || bb == sb) bb = (bb + 1) % MAX_PLAYERS;

  players[sb].currentBet = SMALL_BLIND;
  players[bb].currentBet = BIG_BLIND;
  players[sb].chips -= SMALL_BLIND;
  players[bb].chips -= BIG_BLIND;
  
  pot = SMALL_BLIND + BIG_BLIND;
  currentBet = BIG_BLIND;
}

// Преобразование ранга в строку
String rankStr(Rank r) {
  static const char* symbols[] = {"2","3","4","5","6","7","8","9","10","J","Q","K","A"};
  return symbols[r];
}

// Преобразование масти в строку
String suitStr(Suit s) {
  static const char* symbols[] = {"♥","♦","♣","♠"};
  return symbols[s];
}

// Отрисовка карты
void drawCard(int x, int y, Card c, bool hidden) {
  const int w = 24, h = 32;
  display.drawRect(x, y, w, h, SSD1306_WHITE);
  
  if (hidden) {
    // Рисуем рубашку
    for (int i = 2; i < w - 2; i += 4) {
      for (int j = 2; j < h - 2; j += 4) {
        display.drawPixel(x + i, y + j, SSD1306_WHITE);
      }
    }
    return;
  }
  
  display.setCursor(x + 3, y + 3);
  display.print(suitStr(c.suit));
  display.setCursor(x + 6, y + 16);
  display.print(rankStr(c.rank));
}

// Обновление дисплея
void updateDisplay() {
  display.clearDisplay();
  display.setCursor(0, 0);
  display.printf("Игроки: %d Банк: %d", numPlayers, pot);
  
  // Общие карты
  int startX = (SCREEN_WIDTH - (24 * COMMUNITY_CARDS + 4 * (COMMUNITY_CARDS - 1))) / 2;
  for (int i = 0; i < COMMUNITY_CARDS; i++) {
    int x = startX + i * 28;
    drawCard(x, 20, community[i], i >= revealedCards);
  }
  
  // Карты игроков
  if (gameState != WAITING) {
    for (int p = 0; p < MAX_PLAYERS; p++) {
      if (activePlayers[p]) {
        int y = (p < 2) ? 56 : 8;
        for (int c = 0; c < POCKET_CARDS; c++) {
          int x = 10 + c * 30 + (p % 2) * 64;
          bool show = (p == 0 || gameState == SHOWDOWN);
          drawCard(x, y, players[p].hand[c], !show);
        }
      }
    }
  }
  display.display();
}

// Оценка комбинации
HandRank evaluateHand(int playerIndex) {
  if (!activePlayers[playerIndex]) return HIGH_CARD;
  
  Card all[7];
  all[0] = players[playerIndex].hand[0];
  all[1] = players[playerIndex].hand[1];
  for (int i = 0; i < COMMUNITY_CARDS; i++) {
    all[i + 2] = community[i];
  }

  // Простая реализация - в реальном проекте нужно дописать
  bool hasPair = false;
  for (int i = 0; i < 7; i++) {
    for (int j = i + 1; j < 7; j++) {
      if (all[i].rank == all[j].rank) {
        hasPair = true;
        break;
      }
    }
  }
  
  return hasPair ? ONE_PAIR : HIGH_CARD;
}

// Обработка действий
void handleAction(int action, int amount) {
  if (!activePlayers[currentPlayer]) return;
  
  Player& p = players[currentPlayer];
  switch (action) {
    case 0: // FOLD
      p.folded = true;
      break;
      
    case 1: // CHECK
      // Доступно только если ставка = 0
      break;
      
    case 2: // CALL
      if (currentBet > p.currentBet) {
        int callAmount = currentBet - p.currentBet;
        if (callAmount > p.chips) callAmount = p.chips;
        p.chips -= callAmount;
        p.currentBet += callAmount;
        pot += callAmount;
      }
      break;
      
    case 3: // BET/RAISE
      if (amount > p.chips) amount = p.chips;
      p.chips -= amount;
      p.currentBet += amount;
      pot += amount;
      currentBet = p.currentBet;
      break;
  }
  
  // Переход к следующему игроку
  do {
    currentPlayer = (currentPlayer + 1) % MAX_PLAYERS;
  } while (!activePlayers[currentPlayer] && currentPlayer != dealerPos);
  
  lastActionTime = millis();
}

// Генерация HTML
String generateHTML(int playerId) {
  String html = R"=====(
<!DOCTYPE html>
<html>
<head>
  <meta charset='UTF-8'>
  <meta name='viewport' content='width=device-width, initial-scale=1'>
  <title>Покерный стол</title>
  <style>
    body {
      font-family: Arial, sans-serif;
      background-color: #2c5f2d;
      color: white;
      text-align: center;
      padding: 20px;
    }
    .card {
      display: inline-block;
      width: 60px;
      height: 90px;
      background: white;
      border-radius: 5px;
      margin: 5px;
      padding: 5px;
      color: black;
      font-weight: bold;
      box-shadow: 2px 2px 5px rgba(0,0,0,0.3);
    }
    .red { color: red; }
    .hidden {
      background: #0066cc;
      background-image: repeating-linear-gradient(
        45deg,
        rgba(255,255,255,0.1),
        rgba(255,255,255,0.1) 10px,
        transparent 10px,
        transparent 20px
      );
    }
    button {
      padding: 10px 20px;
      background: #4CAF50;
      border: none;
      color: white;
      border-radius: 5px;
      margin: 5px;
      font-size: 16px;
      cursor: pointer;
    }
    button:disabled {
      background: #cccccc;
    }
    .container {
      max-width: 600px;
      margin: 0 auto;
      background: rgba(0, 0, 0, 0.3);
      padding: 20px;
      border-radius: 10px;
    }
  </style>
</head>
<body>
  <div class="container">
    <h1>Покерный стол</h1>
    <div>Статус: )=====";
    
  // Добавляем статус игры
  switch (gameState) {
    case WAITING: html += "Ожидание игроков"; break;
    case PREFLOP: html += "Префлоп"; break;
    case FLOP: html += "Флоп"; break;
    case TURN: html += "Терн"; break;
    case RIVER: html += "Ривер"; break;
    case SHOWDOWN: html += "Вскрытие карт"; break;
  }
  
  html += R"=====(</div>
    <div>Банк: )=====";
  html += pot;
  html += R"=====(</div>
    <div>Общие карты: )=====";
  
  // Отображаем общие карты
  for (int i = 0; i < COMMUNITY_CARDS; i++) {
    if (i < revealedCards) {
      html += "<span class='card ";
      html += (community[i].suit == HEARTS || community[i].suit == DIAMONDS) ? "red" : "";
      html += "'>";
      html += rankStr(community[i].rank);
      html += suitStr(community[i].suit);
      html += "</span>";
    } else {
      html += "<span class='card hidden'></span>";
    }
  }
  
  // Отображаем карты игрока
  if (playerId != -1 && activePlayers[playerId]) {
    html += R"=====(
    <div>Ваши карты: )=====";
    
    for (int i = 0; i < POCKET_CARDS; i++) {
      html += "<span class='card ";
      html += (players[playerId].hand[i].suit == HEARTS || players[playerId].hand[i].suit == DIAMONDS) ? "red" : "";
      html += "'>";
      html += rankStr(players[playerId].hand[i].rank);
      html += suitStr(players[playerId].hand[i].suit);
      html += "</span>";
    }
    
    html += R"=====(</div>
    <div>
      <button onclick="fold()">Фолд</button>
      <button onclick="check()">Чек</button>
      <button onclick="call()">Колл</button>
      <button onclick="raise(50)">Поднять 50</button>
    </div>)=====";
  } else {
    html += R"=====(
    <div>
      <button onclick="joinGame()">Присоединиться</button>
    </div>)=====";
  }
  
  html += R"=====(
  </div>
  <script>
    function joinGame() {
      fetch('/join')
        .then(response => location.reload());
    }
    function fold() {
      fetch('/fold');
    }
    function check() {
      fetch('/check');
    }
    function call() {
      fetch('/call');
    }
    function raise(amount) {
      fetch('/raise?amount=' + amount);
    }
    // Автообновление каждые 5 секунд
    setInterval(() => location.reload(), 5000);
  </script>
</body>
</html>
)=====";
  
  return html;
}

// Обработка клиента
void handleClient(WiFiClient& client) {
  String req = client.readStringUntil('\r');
  int playerId = -1;
  
  // Извлекаем playerId из куки, если есть
  int cookieIndex = req.indexOf("Cookie: playerId=");
  if (cookieIndex != -1) {
    int start = cookieIndex + 17;
    int end = req.indexOf(";", start);
    if (end == -1) end = req.indexOf(" ", start);
    String idStr = req.substring(start, end);
    playerId = idStr.toInt();
  }
  
  if (req.indexOf("GET /join") != -1) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
      if (!activePlayers[i]) {
        activePlayers[i] = true;
        numPlayers++;
        playerId = i;
        break;
      }
    }
  }
  else if (req.indexOf("GET /fold") != -1) handleAction(0);
  else if (req.indexOf("GET /check") != -1) handleAction(1);
  else if (req.indexOf("GET /call") != -1) handleAction(2);
  else if (req.indexOf("GET /raise") != -1) {
    int amt = 0;
    int amtIndex = req.indexOf("amount=");
    if (amtIndex != -1) {
      amt = req.substring(amtIndex + 7).toInt();
    }
    handleAction(3, amt);
  }
  
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/html; charset=utf-8");
  
  // Устанавливаем куки для playerId
  if (playerId != -1) {
    client.print("Set-Cookie: playerId=");
    client.print(playerId);
    client.println("; path=/");
  }
  
  client.println("Connection: close");
  client.println();
  client.println(generateHTML(playerId));
}

// Основной игровой цикл
void gameLoop() {
  switch (gameState) {
    case WAITING:
      if (numPlayers >= 2) {
        buildDeck();
        fisherYatesShuffle();
        dealCards();
        postBlinds();
        gameState = PREFLOP;
        revealedCards = 0;
        dealerPos = 0;
        currentPlayer = (dealerPos + 3) % MAX_PLAYERS; // Первый игрок после блайндов
        lastActionTime = millis();
      }
      break;
      
    case PREFLOP:
      if (millis() - lastActionTime > ACTION_TIMEOUT) {
        handleAction(0); // Фолд по таймауту
      }
      // После завершения раунда
      if (currentPlayer == dealerPos) {
        gameState = FLOP;
        revealedCards = 3;
        lastActionTime = millis();
      }
      break;
      
    case FLOP:
      if (millis() - lastActionTime > ACTION_TIMEOUT) {
        handleAction(0);
      }
      if (currentPlayer == dealerPos) {
        gameState = TURN;
        revealedCards = 4;
        lastActionTime = millis();
      }
      break;
      
    case TURN:
      if (millis() - lastActionTime > ACTION_TIMEOUT) {
        handleAction(0);
      }
      if (currentPlayer == dealerPos) {
        gameState = RIVER;
        revealedCards = 5;
        lastActionTime = millis();
      }
      break;
      
    case RIVER:
      if (millis() - lastActionTime > ACTION_TIMEOUT) {
        handleAction(0);
      }
      if (currentPlayer == dealerPos) {
        gameState = SHOWDOWN;
        lastActionTime = millis();
      }
      break;
      
    case SHOWDOWN:
      if (millis() - lastActionTime > 5000) {
        // Сброс игры после показа карт
        gameState = WAITING;
        for (int i = 0; i < MAX_PLAYERS; i++) {
          players[i].folded = false;
          players[i].currentBet = 0;
        }
        pot = 0;
        currentBet = 0;
        dealerPos = (dealerPos + 1) % MAX_PLAYERS;
      }
      break;
  }
  
  updateDisplay();
}