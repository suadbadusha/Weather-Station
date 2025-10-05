// #include <WiFiManager.h> // https://github.com/tzapu/WiFiManager
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <RTClib.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <EEPROM.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <esp_system.h>


//Variables
int i = 0;
int statusCode;
const char* ssid = "";
const char* passphrase = "";
String st;
String content;
String esid;
String epass = "";

//Function Decalration
bool testWifi(void);
void launchWeb(void);
void setupAP(void);

//Establishing Local server at port 80
WebServer server(80);

const char* mqttServer = "";
const int mqttPort = 1883;


WiFiClient espClient;
PubSubClient client(espClient);

unsigned long previousMillis_1 = 0;
unsigned long previousMillis_2 = 0;
unsigned long previousMillis_3 = 0;
unsigned long previousMillis_4 = 0;


float totalWaterQuantity;
float volume_ml;
float volume_mm;
float previousVolume_ml;
float previousVolume_mm;

#define TRIG_PIN 12     // GPIO12 for TRIG pin of ULTRASONIC sensor (out)
#define ECHO_PIN 13     // GPIO13 for ECHO pin of ULTRASONIC sensor (in)
#define RLY_1 14         // GPIOO2 for Relay_1 data pin (drain pumb)
#define RLY_2 26        // GPIO18 for Relay_2 data pin (solinoid valve for incomming water)
#define ONE_WIRE_BUS 25  // GPIOO4 for DS18B20 data pin
#define DHT_PIN 33       // GPIOO5 for DHT21 data pin

OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);

DHT dht(DHT_PIN, DHT21);  // Change to DHT22 if using DHT22

// RTC_DS1307 rtc;
RTC_DS3231 rtc;

String getMacAddress() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  String macAddress = "";
  for (int i = 0; i < 6; i++) {
    macAddress += String(mac[i], HEX);
    if (i < 5) macAddress += ":";
  }
  return macAddress;
}

void setup() {
  Serial.begin(115200);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(2,OUTPUT);
  pinMode(RLY_1,OUTPUT);
  pinMode(RLY_2,OUTPUT);
  digitalWrite(RLY_1,HIGH);
  digitalWrite(RLY_2,HIGH);

  Serial.println();
  Serial.println("Disconnecting current wifi connection");
  digitalWrite(2,LOW);
  WiFi.disconnect();
  EEPROM.begin(512); //Initialasing EEPROM
  delay(10);
  pinMode(15, INPUT);
  Serial.println("Startup");

  EEPROM.write(210, 0);
  EEPROM.commit();

  //---------------------------------------- Read eeprom for ssid and pass
  Serial.println("Reading EEPROM ssid");

  for (int i = 0; i < 32; ++i)
  {
    esid += char(EEPROM.read(i));
  }
  for (int i = 32; i < 96; ++i)
  {
    epass += char(EEPROM.read(i));
  }
  WiFi.begin(esid.c_str(), epass.c_str());

  Wire.begin();
  dht.begin();
  sensors.begin();
  rtc.begin();

  // Uncomment the following line to set the RTC to the specified date and time
  // rtc.adjust(DateTime(2023, 10, 28, 15, 23, 50));
  
  // if (!rtc.begin()) {
  //   Serial.println("Couldn't find RTC");
  //   while (1);
  // }

  client.subscribe("Device/connected");
  client.subscribe("Device/type");
  client.subscribe("Device/getMac");
  client.subscribe("Device/MacAddressForGetMac");

  client.setServer(mqttServer, mqttPort);
  client.setCallback(callback);

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Connected to WiFi");
  }
  if (testWifi() && (digitalRead(15) != 1))
  {
    Serial.println("connection status positive");
    Serial.println("publish message");
    return;
  }
  else
  {
    Serial.println("Connection Status Negative / D15 HIGH");
    Serial.println("Turning the HotSpot On");
    launchWeb();
    setupAP();// Setup HotSpot
  }

  Serial.println();
  Serial.println("Waiting.");

  while ((WiFi.status() != WL_CONNECTED))
  {
    // esp_restart();
    Serial.print(".");
    delay(100);
    server.handleClient();
  }
}

void loop() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop();
  //This Mills() function is used to publish live volume Data in every second for Monitoring
  unsigned long currentMillis_1 = millis();
  if (currentMillis_1 - previousMillis_1 >= 1000) {

    long duration;
    float distance_cm;
    float totalDistance = 0;
    const int numReadings = 40; // Number of readings to average


    // Take 10 readings and calculate the total distance
    for (int i = 0; i < numReadings; i++) {
      digitalWrite(TRIG_PIN, LOW);
      delayMicroseconds(2);
      digitalWrite(TRIG_PIN, HIGH);
      delayMicroseconds(10);
      digitalWrite(TRIG_PIN, LOW);
      duration = pulseIn(ECHO_PIN, HIGH);
      distance_cm = duration * 0.034 / 2;
      totalDistance += distance_cm;
      delay(25); // Delay between readings (adjust as needed)
    }
    float averageDistance = totalDistance / numReadings;

    char totalDistanceStr[10];
    dtostrf(averageDistance, 4, 2, totalDistanceStr); 
    String macAddress = getMacAddress();
    client.publish(("Device/"+ macAddress +"/distance").c_str(), totalDistanceStr);

    // Map the distance to volume between xx.xx cm and xx.xx cm
    volume_ml = map(averageDistance, 12.92, 37.85, 600, 0); //cwrdm device
    // volume_ml = map(averageDistance, 8.40, 29.00, 600, 0);
    // Ensure that the volume is within the specified range
    volume_ml = constrain(volume_ml, 0, 600);

    previousVolume_mm = EEPROM.read(210);
    Serial.print("Previous Volume Saved EEPROM = ");Serial.println(previousVolume_mm);

    volume_mm = map(volume_ml,0,600,0,30);
    volume_mm = volume_mm + previousVolume_mm;

    // Print the volume value
    Serial.print("Distance = ");Serial.print(averageDistance);Serial.print(" cm");
    Serial.print("Volume = ");Serial.printf("%.2f ml", volume_ml);
    Serial.print("\tVolume = ");Serial.printf("%.2f mm", volume_mm);Serial.println();

    char totalVolumeStr[10];
    dtostrf(volume_ml, 4, 2, totalVolumeStr); 
    macAddress = getMacAddress();

    sensors.requestTemperatures();
    float ds18b20TempC = sensors.getTempCByIndex(0);

    // Read humidity and temperature from DHT21
    float humidity = dht.readHumidity();
    float dhtTempC = dht.readTemperature();

    // Print the sensor values
    Serial.print("DS18B20 Temperature (C): ");
    Serial.print(ds18b20TempC);
    Serial.print("\tDHT21 Humidity (%): ");
    Serial.print(humidity);
    Serial.print("\tDHT21 Temperature (C): ");
    Serial.println(dhtTempC);

    char SoilTemperatureStr[10];
    dtostrf(ds18b20TempC, 4, 2, SoilTemperatureStr);
    char TemperatureStr[10];
    dtostrf(dhtTempC, 4, 2, TemperatureStr); 
    char HumidityStr[10];
    dtostrf(humidity, 4, 2, HumidityStr);

    client.publish(("Device/"+ macAddress +"/sensor1").c_str(), totalVolumeStr);
    client.publish(("Device/"+ macAddress +"/sensor2").c_str(), TemperatureStr);
    client.publish(("Device/"+ macAddress +"/sensor3").c_str(), HumidityStr);
    client.publish(("Device/"+ macAddress +"/sensor4").c_str(), SoilTemperatureStr);

    
    publishDateTime();
    //publishMacAddress();

    if(volume_ml>=600)
    {
      EEPROM.write(210,volume_mm);
      Serial.println("Water Pumb ON");
      digitalWrite(RLY_1,LOW);
      delay(25000);//Delay taken to drain the water storage tank
      digitalWrite(RLY_1,HIGH);
    }
    else{
      digitalWrite(RLY_1,HIGH);
    }
    previousMillis_1 = currentMillis_1;
  }
  // //Millis() funcition to print/publish total volume of rain in every minute
  char VolumeStr[10];
  unsigned long currentMillis_2 = millis();
  if (currentMillis_2 - previousMillis_2 >= 60000) {//

    Serial.println("Sensor Data with 1 minute delay");
    Serial.print("Volume: ");
    Serial.println(volume_mm);
    dtostrf(volume_mm, 4, 2, VolumeStr);
    String macAddress = getMacAddress();
    client.publish(("Device/"+ macAddress +"/volume").c_str(),VolumeStr);

    previousMillis_2 = currentMillis_2;
  }
  unsigned long currentMillis_3 = millis();
  if (currentMillis_3 - previousMillis_3 >= 900000) {//millis funtion for ON and OFF soilinoid valve
    digitalWrite(RLY_2,LOW);
    Serial.println("Solinoid valve ON");
    delay(2000);
    digitalWrite(RLY_2,HIGH);
    Serial.println("Solinoid valve OFF");
    previousMillis_3 = currentMillis_3;
  }
  unsigned long currentMillis_4 = millis();
  if (currentMillis_4 - previousMillis_4 >= 1800000) {//millis funtion for ON and OFF soilinoid valve
    esp_restart();
    previousMillis_4 = currentMillis_4;
  }
}

//-------------- Fuctions used for WiFi credentials saving and connecting to it which you do not need to change
bool testWifi(void)
{
  int c = 0;
  //Serial.println("Waiting for Wifi to connect");
  while ( c < 20 ) {
    if (WiFi.status() == WL_CONNECTED)
    {
      return true;
    }
    delay(500);
    Serial.print("*");
    c++;
  }
  Serial.println("");
  Serial.println("Connect timed out, opening AP");
  return false;
}

void launchWeb()
{
  Serial.println("");
  if (WiFi.status() == WL_CONNECTED)
  Serial.println("WiFi connected");
  Serial.print("Local IP: ");
  Serial.println(WiFi.localIP());
  Serial.print("SoftAP IP: ");
  Serial.println(WiFi.softAPIP());
  createWebServer();
  // Start the server
  server.begin();
  Serial.println("Server started");
}

void setupAP(void)
{
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  int n = WiFi.scanNetworks();
  Serial.println("scan done");
  if (n == 0)
    Serial.println("no networks found");
  else
  {
    Serial.print(n);
    Serial.println(" networks found");
    for (int i = 0; i < n; ++i)
    {
      // Print SSID and RSSI for each network found
      Serial.print(i + 1);
      Serial.print(": ");
      Serial.print(WiFi.SSID(i));
      Serial.print(" (");
      Serial.print(WiFi.RSSI(i));
      Serial.print(")");
      //Serial.println((WiFi.encryptionType(i) == ENC_TYPE_NONE) ? " " : "*");
      delay(10);
    }
  }
  Serial.println("");
  st = "<ol>";
  for (int i = 0; i < n; ++i)
  {
    // Print SSID and RSSI for each network found
    st += "<li>";
    st += WiFi.SSID(i);
    st += " (";
    st += WiFi.RSSI(i);

    st += ")";
    //st += (WiFi.encryptionType(i) == ENC_TYPE_NONE) ? " " : "*";
    st += "</li>";
  }
  st += "</ol>";
  delay(100);
  WiFi.softAP("OpulanaceTechnologies", "");
  Serial.println("Initializing_softap_for_wifi credentials_modification");
  launchWeb();
  Serial.println("over");
}

void createWebServer()
{
  {
    server.on("/", []() {

      IPAddress ip = WiFi.softAPIP();
      String ipStr = String(ip[0]) + '.' + String(ip[1]) + '.' + String(ip[2]) + '.' + String(ip[3]);
      // HTML content with updated inline styles for Arduino

      String content = "<!DOCTYPE HTML>\r\n<html>";

      // Add inline styles to center the content and make it attractive
      content += "<body style=\"display: flex; flex-direction: column; align-items: center; justify-content: center; min-height: 100vh; font-family: Arial, sans-serif;\">";
      content += "<h1 style=\"text-align: center;\">Wifi Credentials Update page</h1>";
      // Assuming ipStr and st are defined and contain the respective values
      content += "<p style=\"text-align: center;\">" + st + "</p>";
      content += "<form method='post' action='setting' style=\"display: flex; flex-direction: column; align-items: center;\">";
      content += "<input name='ssid' placeholder='ENTER YOUR SSID' length=32 style=\"padding: 12px; margin-bottom: 10px; width: 200%; border: 1px solid #ccc; border-radius: 5px;\">";
      content += "<input name='pass' type='password' id='passwordInput' placeholder='ENTER YOUR PASSWORD' length=64 style=\"padding: 12px; margin-bottom: 10px; width: 200%; border: 1px solid #ccc; border-radius: 5px;\">";
      content += "<input type='checkbox' onclick='togglePasswordVisibility()'> Show Password";
      content += "<input type='submit' onmousedown=\"this.style.backgroundColor='darkgreen'\" onmouseup=\"this.style.backgroundColor='blue'\" onmouseleave=\"this.style.backgroundColor='blue'\" onmouseenter=\"this.style.backgroundColor='green'\" style=\"padding: 15px 30px; margin-top:10px; font-size:16px; background-color: blue; color: white; border: none; border-radius: 5px; cursor: pointer;\">";
      content += "</form>";
      // JavaScript function to toggle password visibility
      content += "<script>";
      content += "function togglePasswordVisibility() {";
      content += "  var passwordInput = document.getElementById('passwordInput');";
      content += "  if (passwordInput.type === 'password') {";
      content += "    passwordInput.type = 'text';";
      content += "  } else {";
      content += "    passwordInput.type = 'password';";
      content += "  }";
      content += "}";
      content += "</script>";
      content += "</body></html>";

      server.send(200, "text/html", content);
    });
    server.on("/scan", []() {
      //setupAP();
      IPAddress ip = WiFi.softAPIP();
      String ipStr = String(ip[0]) + '.' + String(ip[1]) + '.' + String(ip[2]) + '.' + String(ip[3]);

      content = "<!DOCTYPE HTML>\r\n<html>go back";
      server.send(200, "text/html", content);
    });

    server.on("/setting", []() {
      String qsid = server.arg("ssid");
      String qpass = server.arg("pass");
      if (qsid.length() > 0 && qpass.length() > 0) {
        Serial.println("clearing eeprom");
        for (int i = 0; i < 96; ++i) {
          EEPROM.write(i, 0);
        }
        Serial.println(qsid);
        Serial.println("");
        Serial.println(qpass);
        Serial.println("");

        Serial.println("writing eeprom ssid:");
        for (int i = 0; i < qsid.length(); ++i)
        {
          EEPROM.write(i, qsid[i]);
          Serial.print("Wrote: ");
          Serial.println(qsid[i]);
        }
        Serial.println("writing eeprom pass:");
        for (int i = 0; i < qpass.length(); ++i)
        {
          EEPROM.write(32 + i, qpass[i]);
          Serial.print("Wrote: ");
          Serial.println(qpass[i]);
        }
        EEPROM.commit();

        content = "{\"Success\":\"saved to eeprom... reset to boot into new wifi\"}";
        statusCode = 200;
        ESP.restart();
      } else {
        content = "{\"Error\":\"404 not found\"}";
        statusCode = 404;
        Serial.println("Sending 404");
      }
      server.sendHeader("Access-Control-Allow-Origin", "*");
      server.send(statusCode, "application/json", content);

    });
  }
}
String receivedMessage = "";
void callback(char* topic, byte* payload, unsigned int length) {
  // Handle incoming MQTT messages if needed
  // Serial.print("Message arrived in topic: ");
  // Serial.println(topic);
  // receivedMessage = "";

  // // Append each character from the payload to the receivedMessage String
  // for (unsigned int i = 0; i < length; i++) {
  //   receivedMessage += (char)payload[i];
  // }

  // // Print the received message
  // Serial.print("Received Message: ");
  // Serial.println(receivedMessage);

  // Check the topic and take appropriate actions
  String macAddress = getMacAddress();
  if (strcmp(topic, "Device/getMac") == 0) {
    Serial.println("getting Mac Address....");
    client.publish("Device/MacAddressForGetMac",macAddress.c_str());
  }
  if (strcmp(topic, ("Device/"+ macAddress +"/Restart").c_str()) == 0) {
    esp_restart();
  }
}

void reconnect() {
  while (!client.connected()) {
    if (client.connect("esp32-client")) {
      Serial.println("Connected to MQTT broker");

      String macAddress = getMacAddress();

      client.subscribe("Device/connected");
      client.subscribe("Device/type");
      client.subscribe("Device/getMac");
      client.subscribe("Device/MacAddressForGetMac");
      // client.subscribe(("Device/"+ macAddress +"/Restart").c_str());
      client.subscribe(("Device/"+ macAddress +"/distance").c_str());
      // client.subscribe(("Device/"+ macAddress +"/sensor1").c_str());
      // client.subscribe(("Device/"+ macAddress +"/sensor2").c_str());
      // client.subscribe(("Device/"+ macAddress +"/sensor3").c_str());

      client.publish("Device/connected","Device Connected Successfully");
      digitalWrite(2,HIGH);
    } else {
      Serial.print("Failed to connect to MQTT broker. Retrying in 5 seconds...");
      esp_restart();
      delay(5000);
    }
  }
}

void publishDateTime() {
  DateTime now = rtc.now();
  char timeStr[9];
  char dateStr[11];

  // snprintf(timeStr, sizeof(timeStr), "%02d:%02d:%02d",now.hour(),now.minute(),now.second());
  String time = String(now.hour())+":"+String(now.minute())+":"+String(now.second());
  String date = String(now.year())+"-"+String(now.month())+"-"+String(now.day());

  Serial.print("Date: ");
  Serial.print(date);
  Serial.print("\tTime: ");
  Serial.println(timeStr);
  Serial.println();

  String macAddress = getMacAddress();

  client.publish(("Device/"+ macAddress +"/time").c_str(), timeStr);
  client.publish(("Device/"+ macAddress +"/date").c_str(), date.c_str());
  client.publish(("Device/"+ macAddress +"/type").c_str(),"RainFallSensor");
}
