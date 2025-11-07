#include <Arduino.h>
#include <DHT.h>

#define DHTPIN 11
#define DHTTYPE DHT11
#define PIR1 26
#define PIR2 27
#define LIGHT 34
#define CLAP 18

#define MOTOR_PIN 25
#define LED_PIN 4

#define MOTOR_PWM_CH 0
#define MOTOR_FREQ 20000
#define MOTOR_RES 8

DHT dht(DHTPIN, DHTTYPE);

QueueHandle_t motionqueue;
QueueHandle_t securityqueue;
QueueHandle_t tempqueue;
QueueHandle_t logqueue;

typedef struct {
  float temp;
  float humid;
  unsigned long time;
} tempsensor;

typedef struct {
  uint8_t sensorid;
  unsigned long time;
} motionsensor;

typedef struct {
  const char* eventtitle;
  String payload;
  unsigned long time;
} logvalue;

volatile float g_defaulttemp = 26.0;
volatile bool g_lightstate = false;
volatile bool g_nightmode = false;
bool g_currentlight = false;
unsigned int clapgap = 1000; 
bool lastclap = false;
float basePWM = 60.0;
float maxPWM = 255.0;

void temptask(void* pv);
void motiontask(void* pv);
void taskcontrol(void* pv);
void logtask(void* pv);
void userinput(void* pv);
void claptask(void* pv);
void setlight(bool on);
void setMotorPWM(uint8_t pwmv);
String timeStrFromMs(unsigned long ms);

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("system started");
  dht.begin();

  pinMode(PIR1, INPUT);
  pinMode(PIR2, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(CLAP, INPUT);

  ledcSetup(MOTOR_PWM_CH, MOTOR_FREQ, MOTOR_RES);
  ledcAttachPin(MOTOR_PIN, MOTOR_PWM_CH);
  setMotorPWM(0);

  motionqueue = xQueueCreate(10, sizeof(motionsensor));
  securityqueue = xQueueCreate(10, sizeof(motionsensor));
  tempqueue = xQueueCreate(5, sizeof(tempsensor));
  logqueue = xQueueCreate(20, sizeof(logvalue));

  if (!motionqueue || !securityqueue || !tempqueue || !logqueue) {
    Serial.println("failed to create queue...");
    while (1) vTaskDelay(pdMS_TO_TICKS(200));
  }

  xTaskCreatePinnedToCore(temptask, "temptask", 4096, NULL, 2, NULL, 1);
  xTaskCreatePinnedToCore(motiontask, "motiontask", 4096, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(taskcontrol, "taskcontrol", 4096, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(logtask, "logtask", 4096, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(userinput, "userinput", 4096, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(claptask, "claptask", 4096, NULL, 3, NULL, 1);

  Serial.println("setup completed!, ready to go..");
}

void userinput(void* pv) {
  String input = "";
  for (;;) {
    while (Serial.available()) {
      char c = (char)Serial.read();
      if (c == '\n' || c == '\r') {
        input.trim();
        if (input.length() > 0) {
          if (input.startsWith("SET ")) {
            String num = input.substring(4);
            float v = num.toFloat();
            if (v > 10 && v < 40) {
              g_defaulttemp = v;
              logvalue msg = {"USER", "set target temperature: " + String(v, 1), millis()};
              xQueueSend(logqueue, &msg, 0);
            } else {
              Serial.println("INVALID INPUT! give anything between 11 to 39");
            }
          } else if (input.equalsIgnoreCase("NIGHT ON")) {
            g_nightmode = true;
            logvalue msg = {"USER", "Night mode ON", millis()};
            xQueueSend(logqueue, &msg, 0);
          } else if (input.equalsIgnoreCase("NIGHT OFF")) {
            g_nightmode = false;
            logvalue msg = {"USER", "Night mode OFF", millis()};
            xQueueSend(logqueue, &msg, 0);
          } else if (input.equalsIgnoreCase("STATUS")) {
            Serial.printf("Target temp: %.1f C\n", g_defaulttemp);
            Serial.printf("Night Mode: %s\n", g_nightmode ? "ON" : "OFF");
          } else {
            Serial.println("INVALID INPUT! try eg: 'SET 32' or 'NIGHT ON' or 'STATUS' ");
          }
        }
        input = "";
      } else {
        input += c;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

void logtask(void* pv) {
  const TickType_t logdelay = pdMS_TO_TICKS(500);
  logvalue e;
  for (;;) {
    if (xQueueReceive(logqueue, &e, logdelay) == pdPASS) {
      String logmsg = String("[") + e.eventtitle + "] " + e.payload + " at " + timeStrFromMs(e.time);
      Serial.println(logmsg);
    }
  }
}

void motiontask(void* pv) {
  const TickType_t motiondelay = pdMS_TO_TICKS(200);
  bool last1 = false;
  bool last2 = false;
  motionsensor ms;
  for (;;) {
    bool sen1 = digitalRead(PIR1) == HIGH;
    bool sen2 = digitalRead(PIR2) == HIGH;
    unsigned long ts = millis();
    if (sen1 && !last1) {
      ms.sensorid = 1;
      ms.time = ts;
      xQueueSend(motionqueue, &ms, 0);
      logvalue msg = {"motionsensor 1", "movement in s1", ts};
      xQueueSend(logqueue, &msg, pdMS_TO_TICKS(200));
    }
    if (sen2 && !last2) {
      ms.sensorid = 2;
      ms.time = ts;
      xQueueSend(motionqueue, &ms, 0);
      logvalue msg = {"motionsensor 2", "movement in s2", ts};
      xQueueSend(logqueue, &msg, pdMS_TO_TICKS(200));
    }
    last1 = sen1;
    last2 = sen2;
    vTaskDelay(motiondelay);
  }
}

void temptask(void* pv) {
  const TickType_t tempdelay = pdMS_TO_TICKS(2000);
  tempsensor tm;
  for (;;) {
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    unsigned long ts = millis();
    if (isnan(t) || isnan(h)) {
      Serial.println("unknown value...");
    } else {
      tm.temp = t;
      tm.humid = h;
      tm.time = ts;
      if (xQueueSend(tempqueue, &tm, (TickType_t)10) == pdPASS) {
        logvalue msg = {"Temptask", "current temperature = " + String(t, 1) + " and humidity = " + String(h, 1), ts};
        xQueueSend(logqueue, &msg, (TickType_t)100);
      } else {
        logvalue msg = {"Temptask QUEUE FULL !!!!!", "current temperature = " + String(t, 1) + " and humidity = " + String(h, 1), ts};
        xQueueSend(logqueue, &msg, (TickType_t)100);
      }
    }
    vTaskDelay(tempdelay);
  }
}

void claptask(void* pv) {
  const TickType_t clapdelay = pdMS_TO_TICKS(50);
  unsigned long lastclaptime = 0;
  unsigned int clapdebounce = 200;
  for (;;) {
    int val = digitalRead(CLAP); 
    unsigned long now = millis();

    if (val == HIGH && (now - lastclaptime) > clapdebounce) {
      if (!lastclap) {
        lastclap = true;
        lastclaptime = now;
      } else {
        if ((now - lastclaptime) <= clapgap) {
          g_currentlight = !g_currentlight;
          setlight(g_currentlight);
          logvalue msg = {"ClapTask", String("Clap toggled light to ") + (g_currentlight ? "ON" : "OFF"), now};
          xQueueSend(logqueue, &msg, 0);
        }
        lastclap = true;
        lastclaptime = now;
      }
    }

    if (lastclap && (now - lastclaptime) > clapgap) {
      lastclap = false;
    }

    vTaskDelay(clapdelay);
  }
}

void taskcontrol(void* pv) {
  const unsigned long lightAutoOff = 60000UL;
  unsigned long lastlighton = 0;
  tempsensor tt;
  motionsensor mm;

  for (;;) {
    if (xQueueReceive(tempqueue, &tt, 0) == pdPASS) {
      float curtemp = tt.temp - g_defaulttemp;
      float pwm = 0.0;
      if (curtemp > 0) {
        pwm = basePWM + (curtemp * (maxPWM - basePWM) / 10.0);
      } else {
        pwm = basePWM;
      }
      if (pwm < 0) pwm = 0;
      if (pwm > 255) pwm = 255;
      setMotorPWM((uint8_t)pwm);
      logvalue msg = {"TempControl", "Temperature reading: " + String(tt.temp, 1), tt.time};
      xQueueSend(logqueue, &msg, (TickType_t)100);
    }

    if (xQueueReceive(motionqueue, &mm, 0) == pdTRUE) {
      lastlighton = mm.time;
      if (mm.sensorid == 1) {
        if (!g_nightmode) {
          int ldr = analogRead(LIGHT);
          bool isdark = (ldr > 1500);
          if (isdark) {
            setlight(true);
            g_currentlight = true;
            logvalue msg = {"motionControl", "motion detected - light turned ON", mm.time};
            xQueueSend(logqueue, &msg, (TickType_t)100);
          } else {
            logvalue msg = {"motionControl", "motion detected but it's not dark yet", mm.time};
            xQueueSend(logqueue, &msg, (TickType_t)100);
          }
        } else {
          logvalue msg = {"motionControl", "Night mode is on - won't auto turn on light", mm.time};
          xQueueSend(logqueue, &msg, (TickType_t)100);
        }
      }
      if (mm.sensorid == 2) {
        logvalue msg = {"motionControl", "ALERT!! Motion Detected on sensor 2", mm.time};
        xQueueSend(logqueue, &msg, (TickType_t)100);
      }
    }

    if (!g_nightmode && g_lightstate && lastlighton != 0) {
      if (millis() - lastlighton > lightAutoOff) {
        setlight(false);
        g_currentlight = false;
        logvalue msg = {"AutoLightOff", "Light auto turned OFF", millis()};
        xQueueSend(logqueue, &msg, 0);
        lastlighton = 0;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

void setlight(bool on) {
  g_lightstate = on;
  digitalWrite(LED_PIN, on ? HIGH : LOW);
}

void setMotorPWM(uint8_t pwmv) {
  ledcWrite(MOTOR_PWM_CH, pwmv);
}

String timeStrFromMs(unsigned long ms) {
  unsigned long s = ms / 1000;
  unsigned long m = s / 60;
  unsigned long h = m / 60;
  s = s % 60;
  m = m % 60;
  unsigned long ms_rem = ms % 1000;
  char buf[32];
  snprintf(buf, sizeof(buf), "%lu:%02lu:%02lu.%03lu", h, m, s, ms_rem);
  return String(buf);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}