# GNSS-LoRa Hybrid Positioning System

**InDoorLora** — A real-time hybrid indoor/outdoor positioning system using LoRa radio fingerprinting, N-Lateration, and HMM-Viterbi tracking. Deployed and tested at **UFR STGI, Montbéliard** and **FEMTO-ST Research Laboratory**.

[![YouTube Demo](https://img.shields.io/badge/Watch-Demo-red?logo=youtube)](https://youtu.be/a01kbRdlorE)

---

## Demo Video

[![InDoorLora Demo](images/Screenshot%202026-06-22%20003738.png)](https://youtu.be/a01kbRdlorE)

**Watch the full demonstration on YouTube:**

[**https://youtu.be/a01kbRdlorE**](https://youtu.be/a01kbRdlorE)

The video shows the real-time dashboard in action — both indoor (SVG room map) and campus (OpenStreetMap overlay) modes, with all three positioning algorithms running simultaneously.

---

## System Overview

```
┌─────────────────────────────────────────────────────────────────┐
│                    4× LoRa Emitters (E0-E3)                      │
│           Adafruit Feather M0 + RFM95W @ 868.1 MHz               │
│                    TDMA: 500ms cycle, 2 Hz                       │
└──────────┬──────────┬──────────┬──────────┬──────────────────────┘
           │          │          │          │
           ▼          ▼          ▼          ▼
┌──────────────────────────────────────────────────────────────────┐
│                USRP B200mini  /  LoRa Sniffer                     │
│              (usrp_lora_bridge.py)  (reciver.ino)                │
│                      RSSI + SNR via ZMQ                          │
└──────────────────────────────┬───────────────────────────────────┘
                               │ ZMQ PUB (tcp://127.0.0.1:5556)
                               ▼
┌──────────────────────────────────────────────────────────────────┐
│                  positioning_server.py                            │
│  ┌──────────┐  ┌──────────────┐  ┌──────────────┐                │
│  │ N-Lat    │  │ K-NN FP      │  │ HMM-Viterbi  │                │
│  │ WLS + EMA│  │ IDW K=3      │  │ Markov Chain │                │
│  └──────────┘  └──────────────┘  └──────────────┘                │
│               WebSocket (ws://127.0.0.1:8765)                    │
│               SQLite (indoorlora.db)                             │
└──────────────────────────────┬───────────────────────────────────┘
                               │ WebSocket JSON
                               ▼
┌──────────────────────────────────────────────────────────────────┐
│                 InDoorLora_Dashboard.html                         │
│     SVG Room Map  +  Leaflet OSM Map  +  RSSI Bars               │
│     Algorithm Trails  +  Range Circles  +  Event Log             │
└──────────────────────────────────────────────────────────────────┘
```

---

## Architecture

### 1. LoRa Emitters (Hardware Layer)

Four Adafruit Feather M0 boards with RFM95W modules act as beacon emitters. They use **TDMA** (Time Division Multiple Access) to transmit without collisions on a 500ms cycle (2 Hz per emitter).

| Emitter | ID | TX Offset | Role |
|---------|----|-----------|------|
| **E0**  | 0  | 0 ms      | Master clock — transmits every 500ms |
| **E1**  | 1  | 100 ms    | Slave — syncs to E0 |
| **E2**  | 2  | 200 ms    | Slave — syncs to E0 |
| **E3**  | 3  | 300 ms    | Slave — syncs to E0 |

**Protocol:** The payload is a lightweight CSV string:
```
UE07,13,<EMITTER_ID>,<SEQUENCE_NUMBER>
```

Each emitter has its own Arduino sketch in `emertters/E0/` through `emertters/E3/`. The `e4/` variant includes CSMA (Carrier-Sense Multiple Access) backoff for environments where clock drift might cause collisions.

Key LoRa parameters:
- **Frequency:** 868.1 MHz (EU ISM band)
- **Bandwidth:** 125 kHz
- **Spreading Factor:** SF7
- **TX Power:** 5-13 dBm (configurable)

### 2. Signal Capture Layer

Two capture methods are supported:

#### USRP B200mini (GNU Radio / UHD)
`usrp_lora_bridge.py` uses an Ettus USRP B200mini SDR to capture all four LoRa channels simultaneously. A **burst-pattern TDMA detector** identifies which emitter is transmitting based on inter-burst timing (~100ms spacing), making it robust to clock drift.

```bash
python usrp_lora_bridge.py                          # Auto-detect emitters
python usrp_lora_bridge.py --map 2:0,0:2             # Remap slots if IDs are swapped
python usrp_lora_bridge.py --gain 60 --debug          # Higher gain + verbose output
```

#### LoRa Sniffer (Arduino)
`emertters/reciver/reciver.ino` provides a simple receiver sketch that prints RSSI over Serial — useful for verifying emitters are working.

### 3. Emitter Mapping Wizard

`find_emitter_map.py` automates the process of identifying which physical emitter corresponds to which system ID. Stand next to each corner when prompted — the tool measures RSSI and outputs the correct `--map` parameter.

```bash
python find_emitter_map.py
```

### 4. Positioning Server

`positioning_server.py` is the core of the system. It:
- Listens for LoRa packets via ZMQ SUB (from USRP bridge or simulation)
- Parses RSSI/SNR from incoming packets
- Runs **3 algorithms in parallel** on every packet
- Serves a **WebSocket API** (`ws://127.0.0.1:8765`)
- Persists calibration data in **SQLite** (`indoorlora.db`)
- Supports both indoor rooms and outdoor campus modes

**Usage:**
```bash
python positioning_server.py              # Real hardware mode
python positioning_server.py --sim        # Simulation mode (starts lora_rx_sim.py)
```

**Database Schema (v2):**
- `locations` — room/campus metadata with GPS reference
- `anchors` — emitter positions (x,y for indoor, lat/lng for campus)
- `grid_points` — calibration grid points
- `calibration_data` — per-point, per-anchor RSSI readings
- `rssi_log` — streaming position estimates
- `campus_presets` — GPS shortcuts for known sites (UFR STGI, Fort du Mont-Bart, FEMTO-ST)

### 5. Positioning Algorithms

#### A) N-Lateration (Geometric Ranging)
Converts RSSI to distance using the log-distance path loss model:
```
distance = 10 ^ ((A - RSSI) / (10 × N))
```
Where A = -42 dBm (RSSI at 1m), N = 2.2 (path loss exponent).

- **Weighted Least-Squares** solver with bounds clipping
- **EMA smoothing** (α = 0.15) for temporal stability
- **Circle intersections** — geometric C(N,2) range-circle intersection computation
- **Confidence estimation** — rolling RMS spread of last 20 raw estimates

#### B) K-NN Fingerprinting (Radio Map)
Compares live RSSI vector against a pre-calibrated radio map using Euclidean distance in signal space, then applies **Inverse-Distance Weighted** (IDW) average of the K=3 nearest neighbors.

- Requires **site survey calibration** at known grid points (60 samples/point)
- Stability threshold prevents jitter when estimate barely changes
- Supports synthetic map generation for testing

#### C) HMM Viterbi (Temporal Tracking)
A **Hidden Markov Model** with physics-based transition matrix (Gaussian kernel over state coordinates, σ = 1.5m). Each grid point is a hidden state; RSSI observations drive emission likelihoods.

- Transition matrix: `A[i,j] ∝ exp(-distance(s_i, s_j) / σ)`
- Self-loop boost before row normalization (Hoang et al. 2014)
- Log-domain Viterbi for numerical stability
- Provides temporal smoothing — naturally rejects outliers

### 6. Web Dashboard

`InDoorLora_Dashboard.html` — a real-time engineering dashboard with:

**Indoor Mode (SVG):**
- Room map with grid points and 4 anchor emitters
- Click to place ground truth, compute MAE/RMSE in real-time
- Range circles, intersection markers, confidence radius
- Per-algorithm trails and toggle visibility

**Campus Mode (Leaflet OSM):**
- OpenStreetMap tiles with GPS-tagged anchors (draggable)
- Walking guide overlay for systematic calibration
- Add calibration points via GPS or map click
- Real-time position markers for all 3 algorithms

**Controls:**
- Create/manage locations (indoor rooms or campus sites)
- Calibrate grid points (60 samples per point with progress bar)
- Export/import fingerprint maps (JSON)
- Save training datasets to `data/` folder

---

## Directory Structure

```
├── positioning_server.py          # Main server (ZMQ + WebSocket + SQLite + 3 algos)
├── usrp_lora_bridge.py            # USRP B200mini LoRa bridge
├── find_emitter_map.py            # Auto emitter mapping wizard
├── InDoorLora_Dashboard.html      # Real-time engineering dashboard
├── indoorlora.db                  # SQLite database
│
├── algorithms/
│   ├── fp.py                      # K-NN Fingerprinting (legacy module)
│   ├── hmm.py                     # HMM-Viterbi (legacy module)
│   ├── nlat.py                    # N-Lateration (legacy module)
│   └── __init__.py
│
├── data/
│   ├── default/                   # Default radio map + training data
│   ├── M1_ClassRoom_5/            # M1 classroom calibration (25 pts)
│   ├── MYRoom_3/                  # Room calibration data
│   ├── UFR_STGI___Montbéliard_4/  # Campus outdoor calibration (15 pts)
│   ├── M1_ClassRoom_radio_map.json
│   ├── test_algo.db
│   └── logs.db
│
├── fingerprint_maps/
│   ├── index.json                 # Map library index
│   ├── M1 ClassRoom_5.json        # M1 classroom fingerprint map
│   └── UFR STGI _ Montbéliard_4.json  # Campus fingerprint map
│
├── emertters/
│   ├── E0/E0.ino                  # Emitter 0 (Master) Arduino sketch
│   ├── E1/E1.ino                  # Emitter 1 (Slave) Arduino sketch
│   ├── E2/E2.ino                  # Emitter 2 (Slave) Arduino sketch
│   ├── E3/E3.ino                  # Emitter 3 (Slave) Arduino sketch
│   ├── e4/e4.ino                  # Enhanced emitter with CSMA
│   └── reciver/reciver.ino        # LoRa sniffer (receiver)
│
└── images/
    ├── Screenshot 2026-06-22 003738.png    # Dashboard — campus mode with OSM
    ├── Screenshot 2026-06-22 003823.png    # Dashboard — indoor SVG mode
    ├── Screenshot 2026-06-01 105742.png    # M1 calibration RSSI bars
    ├── Screenshot 2026-06-01 141945.png    # Campus OSM with calibration points
    ├── ChatGPT Image Jun 7, 2026, 11_01_16 PM.png   # System architecture diagram
    ├── ChatGPT Image Jun 15, 2026, 05_15_50 PM.png  # Algorithm comparison visualization
    └── Code_Generated_Image (4).png        # TDMA timing diagram
```

---

## Quick Start

### Prerequisites
- Python 3.10+
- Install dependencies:
```bash
pip install numpy scipy websockets pyzmq
```

### 1. Simulation Mode (No Hardware)
```bash
python positioning_server.py --sim
```
Opens the dashboard at `InDoorLora_Dashboard.html` (open in browser). Synthetic data will stream automatically.

### 2. Real Hardware Mode
```bash
# Terminal 1: Start the server
python positioning_server.py

# Terminal 2: Start the USRP bridge
python usrp_lora_bridge.py

# Terminal 3: Open dashboard
start InDoorLora_Dashboard.html
```

### 3. Calibration Workflow
1. Select or create a location (room with dimensions, or campus with GPS)
2. In the sidebar, select a grid point and click **Start**
3. Stand at that physical location for 60 packets (~30 seconds)
4. The point turns green when calibrated
5. Repeat for all desired points — algorithms activate immediately

### 4. Export Data
Click **Save to Data Folder** to export:
- `radio_map.json` — per-point mean RSSI fingerprints
- `training_dataset.csv` — ML-ready CSV (features + labels)
- `location_info.json` — room geometry and anchor positions
- `raw_rssi_log.csv` — streaming live log

---

## Test Sites

| Location | Type | Size | Points | Status |
|----------|------|------|--------|--------|
| **M1 ClassRoom** | Indoor | 6m × 8m | 25 calibrated | ✅ Tested |
| **MY Room** | Indoor | ~3m × 3m | Partial | ✅ Tested |
| **UFR STGI — Montbéliard** | Campus Outdoor | ~60m × 65m | 15 GPS points | ✅ Tested |
| **Fort du Mont-Bart** | Campus Outdoor | — | Preset only | 🗺 Configured |
| **FEMTO-ST Belfort** | Campus Outdoor | — | Preset only | 🗺 Configured |

---

## Calibration Data Sample

M1 ClassRoom calibration (6m × 8m, 1.5m grid step):

| Point | Position | E0 RSSI | E1 RSSI | E2 RSSI | E3 RSSI |
|-------|----------|---------|---------|---------|---------|
| P002 | (0.0, 1.5) | -50.46 | -51.69 | -51.76 | -51.20 |
| P014 | (3.0, 1.5) | -47.31 | -49.99 | -47.86 | -47.55 |
| P026 | (6.0, 1.5) | -58.14 | -54.12 | -56.16 | -55.38 |

Each calibration point collects **60 RSSI samples** per anchor, with mean and standard deviation stored in the fingerprint map.

---

## Campus Mode (GNSS Integration)

The system supports outdoor positioning by projecting GPS coordinates (lat/lng) to local metric (x, y) using an **equirectangular projection** centered at a reference point. This enables:

- Place anchors at real GPS positions on OpenStreetMap
- Add calibration points via smartphone GPS or map click
- Real-time position estimates shown as Leaflet markers on OSM tiles
- Walking guide overlay for systematic site calibration

The campus fingerprint map at **UFR STGI — Montbéliard** covers approximately 60m × 65m with 15 GPS-calibrated points and 4 LoRa anchor nodes placed around the building perimeter.

---

## Screenshots

### Campus Outdoor Mode (OpenStreetMap)
![Campus OSM Dashboard](images/Screenshot%202026-06-22%20003738.png)
*Real-time positioning on OSM with 4 anchor markers, calibration points, and algorithm trails.*

### Indoor Room Mode (SVG)
![Indoor SVG Dashboard](images/Screenshot%202026-06-22%20003823.png)
*SVG room map with grid dots, range circles, and 3-algorithm position overlay.*

### M1 ClassRoom Calibration
![M1 Calibration](images/Screenshot%202026-06-01%20105742.png)
*Calibration in progress with RSSI bars, progress indicator, and calibrated points.*

### Campus OSM Calibration Points
![Campus Calibration](images/Screenshot%202026-06-01%20141945.png)
*Campus outdoor calibration points on OpenStreetMap with walking guide overlay.*

---

## Performance Metrics

The dashboard computes real-time error metrics when ground truth is set:
- **MAE** (Mean Absolute Error) — averaged across all algorithm estimates
- **RMSE** (Root Mean Square Error) — penalizes larger deviations
- Per-algorithm instantaneous error in the Position Estimates panel

---

## License

This project was developed as part of the **Master's final project** at **UFR STGI, Montbéliard**, in collaboration with **FEMTO-ST Research Laboratory**.

---

## References

- Hoang et al. (2014) — *"A Hidden Markov Model for Indoor Tracking"*
- LoRa Alliance — *LoRaWAN Specification*
- Bouchez et al. — *UFR STGI / FEMTO-ST positioning research*
