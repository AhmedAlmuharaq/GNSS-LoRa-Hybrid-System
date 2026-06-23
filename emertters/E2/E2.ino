#include <SPI.h>
#include <RH_RF95.h>

#define RFM95_CS   8
#define RFM95_INT  3
#define RFM95_RST  4
#define RF95_FREQ  868.1

// ====================================================================
// SET THIS FOR EACH DEVICE (0, 1, 2, or 3)
// 0 = Master Clock (E0) - Sets the pace and timing for the room
// 1, 2, 3 = Slaves - Listen to E0 to synchronize their clocks and prevent overlap
// ====================================================================
const int EMITTER_ID = 2;  // <--- Change this to 0, 1, 2, or 3 for each device

const int TX_OFFSET  = EMITTER_ID * 100;

RH_RF95 rf95(RFM95_CS, RFM95_INT);
uint32_t seq = 0;

uint32_t cycle_start = 0;
uint32_t last_tx_time = 0;

void setup() {
    Serial.begin(115200);
    pinMode(RFM95_RST, OUTPUT);
    digitalWrite(RFM95_RST, HIGH);
    digitalWrite(RFM95_RST, LOW);  delay(10);
    digitalWrite(RFM95_RST, HIGH); delay(10);

    if (!rf95.init()) {
        Serial.println("LoRa init failed"); while(1);
    }
    rf95.setFrequency(RF95_FREQ);
    rf95.setModemConfig(RH_RF95::Bw125Cr45Sf128);
    rf95.setTxPower(5, false);
    
    Serial.printf("Ready — EMITTER_ID = %d (Offset = %d ms)\n", EMITTER_ID, TX_OFFSET);
    rf95.setModeRx(); // Ensure the device starts in listening mode
}

void sendBeacon() {
    char payload[32];
    snprintf(payload, sizeof(payload), "UE07,13,%d,%lu", EMITTER_ID, seq++);
    rf95.send((uint8_t*)payload, strlen(payload));
    rf95.waitPacketSent();
    Serial.printf("Time: %lu | Sent: %s\n", millis(), payload);
    rf95.setModeRx(); // Return to listening mode immediately to hear other devices
}

void loop() {
    uint32_t current_time = millis();

    if (EMITTER_ID == 0) {
        // --- MASTER LOGIC (E0) ---
        // Transmits strictly every 500 milliseconds
        if (current_time - last_tx_time >= 500) {
            sendBeacon();
            last_tx_time = millis();
        }
    } 
    else {
        // --- SLAVE LOGIC (E1, E2, E3) ---
        // 1. Listen to the Master (E0) to correct clock drift
        if (rf95.available()) {
            uint8_t buf[RH_RF95_MAX_MESSAGE_LEN];
            uint8_t len = sizeof(buf);
            if (rf95.recv(buf, &len)) {
                buf[len] = '\0';
                // Is this message coming from the Master (E0)?
                if (strncmp((char*)buf, "UE07,13,0,", 10) == 0) {
                    // Time-on-Air (ToA) for the signal is approximately 70ms.
                    // We adjust the cycle start time to perfectly match the Master.
                    cycle_start = current_time - 70; 
                }
            }
        }

        // 2. Transmit in our designated time window
        uint32_t pos = (current_time - cycle_start) % 500;
        if (pos >= TX_OFFSET && pos < TX_OFFSET + 50) {
            if (current_time - last_tx_time > 400) { // Transmit only once per cycle
                sendBeacon();
                last_tx_time = millis();
            }
        }
    }
}