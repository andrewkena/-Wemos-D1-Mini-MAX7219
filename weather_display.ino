#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClient.h>
#include <ArduinoJson.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>

// ---- WiFi ----
const char* ssid = "ВАШ_WIFI";
const char* password = "ВАШ_ПАРОЛЬ";

// ---- OpenWeatherMap ----
const char* apiKey = "ВАШ_КЛЮЧ_OWM";
const float lat = 54.9927;
const float lon = 73.3077;

// ---- Матрица ----
#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 4
#define CS_PIN D8

MD_Parola display = MD_Parola(HARDWARE_TYPE, CS_PIN, MAX_DEVICES);
MD_MAX72XX *mx = display.getGraphicObject();

unsigned long lastWeatherUpdate = 0;
const unsigned long weatherInterval = 600000; // 10 минут

// ---- Данные погоды ----
float g_temp = 0;
int g_weatherId = 800;
float g_windSpeed = 0;
int g_windDirection = 0;
int g_pressure = 0;
int g_humidity = 0;
int g_cloudiness = 0;

// ---- Иконки 8x8 ----
const byte iconSun[8] = {
  B00011000, B10011001, B01011010, B00111100,
  B00111100, B01011010, B10011001, B00011000
};
const byte iconCloud[8] = {
  B00000000, B00111000, B01111100, B11111110,
  B11111111, B11111111, B00000000, B00000000
};
const byte iconRain[8] = {
  B00111000, B01111100, B11111110, B11111111,
  B00000000, B01010100, B00101010, B01010100
};
const byte iconSnow[8] = {
  B00111000, B01111100, B11111110, B11111111,
  B00000000, B10101010, B01010100, B10101010
};
const byte iconStorm[8] = {
  B00111000, B01111100, B11111110, B11111111,
  B00001100, B00011000, B00110000, B00100000
};
const byte iconCloudSun[8] = {
  B00010000, B00111000, B01110100, B01111000,
  B11111100, B11111110, B00000000, B00000000
};
const byte iconFog[8] = {
  B00000000, B11111111, B00000000, B11111111,
  B00000000, B11111111, B00000000, B11111111
};

void setup() {
  Serial.begin(115200);

  display.begin();
  display.setIntensity(2);

  WiFi.begin(ssid, password);
  Serial.print("Подключение к WiFi");

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 120) {
    delay(500);
    Serial.print(".");
    yield();
    attempts++;
  }

  Serial.println(WiFi.status() == WL_CONNECTED
    ? "\nOK, IP: " + WiFi.localIP().toString()
    : "\nWiFi не подключился!");

  fetchWeather();
}

void loop() {
  if (millis() - lastWeatherUpdate > weatherInterval || lastWeatherUpdate == 0) {
    fetchWeather();
    lastWeatherUpdate = millis();
  }

  showIcon(pickIcon(g_weatherId));
  delay(2500);
  display.displayReset();

  showScreen(String(g_temp, 1) + "C");
  showScreen(String(g_windSpeed, 1) + windDirText(g_windDirection));
  showScreen(String(g_pressure) + "mmHg");
  showScreen(String(g_humidity) + "%");
  showScreen(String(g_cloudiness) + "%C");
}

void showScreen(String text) {
  display.displayClear();
  display.displayText(text.c_str(), PA_CENTER, 60, 1800, PA_SCROLL_DOWN, PA_SCROLL_DOWN);
  while (!display.displayAnimate()) {
    yield();
  }
}

void showIcon(const byte* icon) {
  mx->clear();
  for (int row = 0; row < 8; row++) {
    for (int col = 0; col < 8; col++) {
      bool bitOn = icon[row] & (1 << (7 - col));
      mx->setPoint(row, col, bitOn);
    }
  }
}

// Соответствие OpenWeatherMap weather id -> иконка
// https://openweathermap.org/weather-conditions
const byte* pickIcon(int id) {
  if (id == 800) return iconSun;
  if (id == 801 || id == 802) return iconCloudSun;
  if (id == 803 || id == 804) return iconCloud;
  if (id >= 701 && id <= 781) return iconFog;
  if (id >= 300 && id <= 531) return iconRain;
  if (id >= 600 && id <= 622) return iconSnow;
  if (id >= 200 && id <= 232) return iconStorm;
  return iconCloud;
}

String windDirText(int deg) {
  if (deg >= 337 || deg < 23) return "N";
  if (deg < 68) return "NE";
  if (deg < 113) return "E";
  if (deg < 158) return "SE";
  if (deg < 203) return "S";
  if (deg < 248) return "SW";
  if (deg < 293) return "W";
  return "NW";
}

void fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Нет WiFi, пропуск запроса");
    return;
  }

  Serial.println("Свободная память до запроса: " + String(ESP.getFreeHeap()));

  WiFiClient client;
  HTTPClient http;

  String url = "http://api.openweathermap.org/data/2.5/weather?lat=" + String(lat, 4)
             + "&lon=" + String(lon, 4)
             + "&appid=" + apiKey
             + "&units=metric";

  Serial.println("Запрос: " + url);
  http.begin(client, url);
  int code = http.GET();
  Serial.println("HTTP код: " + String(code));

  if (code == 200) {
    String payload = http.getString();
    Serial.println("Ответ: " + payload);

    StaticJsonDocument<1024> doc;
    DeserializationError err = deserializeJson(doc, payload);

    if (!err) {
      g_temp        = doc["main"]["temp"]       | 0.0;
      int pressureHpa = doc["main"]["pressure"] | 0;
      g_pressure    = round(pressureHpa * 0.750062); // гПа -> мм рт.ст.
      g_humidity    = doc["main"]["humidity"]   | 0;
      g_cloudiness  = doc["clouds"]["all"]      | 0;
      g_windSpeed   = doc["wind"]["speed"]      | 0.0;
      g_windDirection = doc["wind"]["deg"]      | 0;
      g_weatherId   = doc["weather"][0]["id"]   | 800;

      Serial.println("Темп: " + String(g_temp) + " Ветер: " + String(g_windSpeed)
        + " Давл: " + String(g_pressure) + "мм рт.ст. Влаж: " + String(g_humidity)
        + " Обл: " + String(g_cloudiness) + " ID: " + String(g_weatherId));
    } else {
      Serial.println("Ошибка парсинга JSON: " + String(err.c_str()));
    }
  } else {
    Serial.println("Ошибка HTTP запроса, код: " + String(code));
  }

  Serial.println("Свободная память после запроса: " + String(ESP.getFreeHeap()));
  http.end();
}
