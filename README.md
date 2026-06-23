# Hybrid GNSS + LoRa Positioning

**A Unified Outdoor / Indoor Localization System**

[![YouTube Demo](https://img.shields.io/badge/Watch%20Demo-YouTube-red?logo=youtube&style=for-the-badge)](https://youtu.be/a01kbRdlorE)

![Hybrid GNSS + LoRa Architecture](images/project_overview.png)

> **Master 1 Internet of Things** — UFR STGI, Université Marie et Louis Pasteur  
> **FEMTO-ST Institute** (DISC) — Academic year 2025–2026

**Authors:**
- Ahmed AL-MUHARAQ
- Malick DIOP
- Cynthia AYETOLOU
- Oumnia CHIOUIKH

**Supervisor:** Prof. Philippe CANALDA - FEMTO-ST Institute (DISC)

---

## YouTube Demo

[![InDoorLora Demo](images/indoorlora_architecture.png)](https://youtu.be/a01kbRdlorE)

**Watch the full demonstration:** [https://youtu.be/a01kbRdlorE](https://youtu.be/a01kbRdlorE)

The video shows the real-time dashboard in action — indoor SVG room mode, campus OpenStreetMap overlay, all three positioning algorithms running simultaneously, and live calibration of grid points.

---

## 1. Problem Statement

GNSS works well in open outdoor areas. Near buildings and inside structures, satellite signals are attenuated by walls and reflected by surfaces, causing rapid degradation or total loss of positioning. Experimental validation at UFR STGI showed that entering the building causes a systematic and rapid total constellation loss. This breaks the continuity required for IoT applications such as asset tracking across indoor/outdoor boundaries, emergency response in complex buildings, and smart building management.

![GNSS Degradation](images/gnss_degradation.png)

The system solves this problem with a hybrid architecture that combines GNSS for outdoor environments and LoRa-based positioning as a local fallback when satellite coverage is unavailable or degraded.

---

## 2. Complete System Architecture

### 2.1 End-to-End Data Pipeline

The system is built as a modular pipeline with clearly separated layers:

```
HARDWARE LAYER (LoRa Emitters)
┌──────────────────────────────────────────────────────────────────────┐
│  4× Adafruit Feather M0 + RFM95W  @ 868.1 MHz, SF7, BW 125 kHz     │
│  TDMA cycle: 500ms  │  Payload: "UE07,13,<ID>,<SEQ>"               │
│  E0=0ms │ E1=100ms │ E2=200ms │ E3=300ms                           │
└──────────┬──────────┬──────────┬────────────────────────────────────┘
           │          │          │
           ▼          ▼          ▼
CAPTURE LAYER
┌──────────────────────────────────────────────────────────────────────┐
│  USRP B200mini SDR (or LoRa sniffer receiver)                       │
│  GNU Radio → Burst-pattern TDMA detector → RSSI extraction          │
│  ZMQ PUB on tcp://127.0.0.1:5556                                    │
└──────────────────────────────────┬───────────────────────────────────┘
                                   │ ZMQ SUB
                                   ▼
PROCESSING LAYER (positioning_server.py)
┌──────────────────────────────────────────────────────────────────────┐
│  ┌─────────────┐  ┌──────────────┐  ┌──────────────┐                │
│  │ N-Lateration│  │ K-NN FP      │  │ HMM Viterbi  │                │
│  │ WLS + EMA   │  │ IDW K=3      │  │ Markov Chain │                │
│  └─────────────┘  └──────────────┘  └──────────────┘                │
│  SQLite DB │ WebSocket (ws://127.0.0.1:8765) │ CampusProjection     │
└──────────────────────────────────┬───────────────────────────────────┘
                                   │ JSON over WebSocket
                                   ▼
VISUALIZATION LAYER (InDoorLora_Dashboard.html)
┌──────────────────────────────────────────────────────────────────────┐
│  SVG Room Map  │  Leaflet OSM Map  │  RSSI Bars  │  Event Log       │
│  Algorithm Trails │ Range Circles │ Confidence  │  Error Metrics    │
└──────────────────────────────────────────────────────────────────────┘
```

### 2.2 TDMA Synchronization

The four LoRa emitters use a master-slave TDMA scheme to avoid packet collisions:

- **E0 (Master):** Transmits strictly every 500ms. All other emitters listen for E0's beacon to correct clock drift.
- **E1, E2, E3 (Slaves):** Listen for the master pattern `"UE07,13,0,"` and resynchronize their cycle start time (accounting for ~70ms Time-on-Air). They transmit in their designated 50ms window:
  - E1 → 100–150ms
  - E2 → 200–250ms
  - E3 → 300–350ms

A CSMA (Carrier-Sense Multiple Access) variant is also provided in `e4/e4.ino` for environments where clock drift might cause TDMA window overlap.

### 2.3 Burst-Pattern TDMA Detector (USRP Bridge)

The `usrp_lora_bridge.py` identifies emitters by their inter-burst timing rather than relying on laptop clock synchronization. The `BurstDetector` class tracks the time between consecutive bursts and assigns emitter IDs based on the timing offset (0ms = E0, 100ms = E1, etc.). This makes the system robust to clock drift between the USRP and the emitters.

### 2.4 Emitter Mapping Wizard

`find_emitter_map.py` automates the process of identifying which physical emitter corresponds to which system ID. By standing near each physical corner while the wizard runs, the tool measures relative RSSI and outputs the correct `--map` parameter for `usrp_lora_bridge.py`.

---

## 3. The Data Pipeline in Detail

### 3.1 From Radio Wave to Database Row

Every position estimate follows this data path:

**Step 1 — LoRa Beacon Transmission:**
Each emitter broadcasts a CSV payload every 500ms:
```
UE07,13,<EMITTER_ID>,<SEQUENCE_NUMBER>
```
The payload encodes: header (UE07), TX power (13 dBm), emitter ID (0–3), and a monotonically increasing sequence counter.

**Step 2 — USRP Capture and Demodulation:**
The USRP B200mini captures the 868.1 MHz channel at 250 kHz sample rate. GNU Radio (running in RadioConda) demodulates the LoRa packets using SF7, BW 125 kHz. For each detected packet, the bridge extracts:
- The decoded payload string
- The hardware RSSI in dBm
- The burst timing relative to the TDMA cycle

**Step 3 — ZMQ Publication:**
The bridge constructs a PDU (Protocol Data Unit) with JSON metadata and sends it over ZMQ PUB:
```
Metadata: {"rssi": -45.3}
Payload:  "UE07,13,2,1847"
```

**Step 4 — Server Ingestion:**
`positioning_server.py` subscribes to the ZMQ socket and parses incoming PDUs. It maintains a **ring buffer** per emitter (most recent RSSI within a 2-second window). Each packet is also logged to the `rssi_log` SQLite table along with the current position estimates.

**Step 5 — Algorithm Execution:**
Every time at least 2 of 4 anchors have recent RSSI values, all three algorithms execute on the current RSSI vector `[RSSI_E0, RSSI_E1, RSSI_E2, RSSI_E3]`:

- **N-Lateration** converts RSSI → distance, runs WLS, applies EMA smoothing
- **K-NN FP** compares against the radio map
- **HMM Viterbi** updates the belief state and returns the most probable position

**Step 6 — WebSocket Broadcast:**
The server broadcasts a JSON `position_update` message to all connected dashboard clients:
```json
{
  "type": "position_update",
  "rssi": {"E0": -45.3, "E1": -52.1, "E2": null, "E3": -48.7},
  "nlat": {"x": 3.21, "y": 4.56},
  "fp":   {"x": 2.89, "y": 4.12},
  "hmm":  {"x": 2.95, "y": 4.08},
  "nlat_raw": {"x": 3.45, "y": 4.78},
  "intersections": [...],
  "uncertainty_m": 0.62
}
```

**Step 7 — Dashboard Rendering:**
The HTML dashboard (throttled to 10 fps) updates SVG position dots, OSM markers, RSSI bar charts, error metrics, and algorithm trails.

### 3.2 Database Schema

The SQLite database (`indoorlora.db`) uses a v2 schema with these tables:

| Table | Purpose |
|---|---|
| `locations` | Room/campus metadata: dimensions, grid step, type (indoor_room/campus_outdoor), GPS reference |
| `anchors` | Emitter positions: local (x,y) for indoor, GPS (lat,lng) for campus, optional building/floor |
| `grid_points` | Calibration grid: label, coordinates, point_type (grid/campus_calib), GPS for campus |
| `calibration_data` | RSSI readings: per grid point, per anchor, with SNR and timestamp |
| `rssi_log` | Live position estimates: streaming log with algorithm outputs |
| `campus_presets` | GPS shortcuts for known sites (UFR STGI, Fort du Mont-Bart, FEMTO-ST) |

### 3.3 Calibration Data Format

Each calibration point collects **60 RSSI samples** per anchor. The fingerprint map stores:

```json
{
  "label": "P014",
  "x": 3.0, "y": 1.5,
  "samples": {
    "E0": {"mean": -47.31, "std": 2.85, "count": 60},
    "E1": {"mean": -49.99, "std": 3.05, "count": 59},
    "E2": {"mean": -47.86, "std": 3.74, "count": 60},
    "E3": {"mean": -47.55, "std": 2.92, "count": 60}
  }
}
```

This is exported as both human-readable JSON (`radio_map.json`) and ML-ready CSV (`training_dataset.csv`):

```csv
label,x,y,lat,lng,point_type,E0,E1,E2,E3
P014,3.0,1.5,,,, -47.31, -49.99, -47.86, -47.55
```

### 3.4 Live Data Log

The `raw_rssi_log.csv` captures every position estimate with timestamps for post-processing:

```csv
timestamp,E0,E1,E2,E3,nlat_x,nlat_y,fp_x,fp_y,hmm_x,hmm_y
2026-05-21T12:02:47.834,nan,nan,-62.6,-48.4,0.0,8.0,4.844,6.174,5.0,4.5
```

---

## 4. Positioning Algorithms

![Positioning Algorithms](images/algorithms.png)

### 4.1 N-Lateration (Geometric Ranging)

**Principle:** RSSI is converted to distance using the log-distance path loss model:
```
d = 10 ^ ((A - RSSI) / (10 × N))
```
where A = -42.0 dBm (RSSI at 1m) and N = 2.2 (path loss exponent).

**Implementation:** The algorithm performs a weighted grid search over the room area, then applies `scipy.optimize.least_squares` for refinement. Each anchor's contribution is weighted by `1 / (distance + 0.5)` to de-emphasize distant, noisier measurements.

**Smoothing:** An exponential moving average (EMA) with α = 0.15 provides temporal stability:
```
P_smoothed = 0.15 × P_raw + 0.85 × P_smoothed_prev
```

**Confidence:** A rolling RMS spread of the last 20 raw estimates quantifies uncertainty. Geometric circle intersections are computed for all C(N,2) anchor pairs.

**Limitations:** RSSI-to-distance conversion is inherently unstable indoors due to multipath, furniture attenuation, and environmental dynamics.

### 4.2 K-NN Fingerprinting (Radio Map)

**Principle:** Instead of modelling the physical channel, this method learns the RSSI signature at each known position during a calibration phase. Each reference point stores:
```
P_i = (x_i, y_i)  →  r_i = [RSSI_E0, RSSI_E1, RSSI_E2, RSSI_E3]
```

**Implementation:** During live positioning, the Euclidean distance in signal space is computed between the live RSSI vector and every calibrated point:
```
sig_dist = sqrt(Σ(r_live[k] - r_calib[i][k])²)
```
The K=3 nearest neighbours are selected. Position is estimated by inverse-distance weighted averaging:
```
P_est = Σ(w_i × P_i) / Σ(w_i)    where  w_i = 1 / (sig_dist_i + ε)
```

**Requirements:** A pre-calibrated radio map covering the area of interest. At least 2 anchors must be visible.

### 4.3 HMM Viterbi (Temporal Tracking)

**Principle:** Indoor positioning is treated as a discrete-state Markov process. Each grid point is a hidden state. The transition probability between states is physics-based:
```
A[i,j] ∝ exp(-distance(P_i, P_j) / σ)    where σ = 1.5m
```
with a self-loop boost applied before row normalization (Hoang et al. 2014).

**Implementation:** The algorithm alternates between prediction and update steps:
1. **Prediction:** `prob = A^T @ prob` (Markov chain evolution)
2. **Update:** `prob[i] *= Π_k exp(-(rssi_live[k] - rssi_calib[i][k])² / 2σ²_obs)` (Gaussian emission likelihood)

The state with maximum posterior probability is the current position estimate. This smooths the trajectory and rejects outliers.

**Key advantage:** HMM naturally provides temporal consistency without explicit filtering parameters.

---

## 5. Classroom Experiment

![Classroom Workflow](images/classroom_workflow.png)

The system was first validated in the **M1 classroom** at UFR STGI:

- **Room dimensions:** approximately 6 m × 8 m
- **Anchor deployment:** Four RFM95W LoRa nodes (E0–E3) placed near the four corners at known coordinates
- **Calibration grid:** 25 reference points at 1.5m spacing, of which 23 were calibrated (60 RSSI samples per point)
- **Capture hardware:** USRP B200mini SDR with GNU Radio demodulation

The classroom deployment served to build the radio fingerprint map and provide a controlled environment for comparing the three positioning algorithms.

---

## 6. Classroom Results

![Classroom Results](images/classroom_results.png)

| Method | MAE (m) | RMSE (m) | Median (m) | P95 (m) |
|---|---:|---:|---:|---:|
| Raw N-Lateration | 1.52 | 1.74 | 1.30 | 3.14 |
| Smoothed N-Lateration | 1.39 | 1.56 | 1.27 | 2.59 |
| Fingerprinting | 0.97 | 1.14 | 0.89 | 1.98 |
| HMM Viterbi | 0.86 | 0.99 | 0.80 | 1.67 |

N-Lateration has the highest error because RSSI-to-distance conversion is unstable indoors — multipath and signal fading distort the relationship between RSSI and physical distance. Fingerprinting improves accuracy by learning the actual signal patterns at each location. HMM gives the best result because it adds temporal consistency, naturally filtering out noisy single-packet estimates.

---

## 7. Campus Extension

![Campus Extension](images/campus_extension.png)

The system was extended from the indoor classroom to the **UFR STGI campus**:

- In the classroom, fingerprints use local Cartesian coordinates: P_i = (x_i, y_i)
- On the campus, anchors and fingerprints use GPS coordinates: P_i = (lat_i, lng_i)
- An **equirectangular projection** (plate-carrée) converts between GPS (lat/lng) and local metric (x, y) using a configurable reference corner
- Anchors are placed on an OpenStreetMap overlay with draggable markers
- Calibration points are added via smartphone GPS or manual map click
- Campus area: approximately 192.9 m × 181.4 m
- Fingerprints are collected along walking paths rather than on a dense grid

The campus mode also includes a **walking guide overlay** that displays a snake-pattern path on OSM for systematic calibration.

---

## 8. Hybrid Decision Engine

![Decision Engine](images/decision_engine.png)

The decision engine selects the positioning mode based on real-time GNSS satellite availability:

- **Case A — GNSS GOOD** (sat ≥ 4, DOP ≤ 2): Full trust in satellite geometry. Standalone GNSS positioning.
- **Case B — GNSS DEGRADED** (1 ≤ sat < 3 or high DOP): GNSS and LoRa estimates are fused. A machine learning model (Random Forest) corrects the fused position using features including GNSS position, number of satellites, DOP, and the four LoRa RSSI values.
- **Case C — GNSS DENIED** (sat = 0): Pure LoRa positioning using Fingerprinting and HMM Viterbi.

---

## 9. Machine Learning Enhancement

![Machine Learning Results](images/ml_results.png)

### 9.1 Approach

A machine learning module was studied to correct positioning errors in the degraded GNSS case. Five regression models were compared via cross-validation: Linear Regression, Ridge, Decision Tree, Random Forest, and Gradient Boosting. A temporal train/test split preserved chronological order to prevent data leakage.

### 9.2 Dataset

The **Indoor 1** dataset contains approximately 42,000 observations with features including RSSI from all four anchors, N-Lateration estimates, Fingerprinting estimates, HMM estimates, and ground truth positions.

### 9.3 Results

| Method | Avg. Error (m) |
|---|---:|
| N-Lateration | 2.22 |
| Fingerprinting | 2.00 |
| HMM | 2.00 |
| **ML Random Forest** | **1.54** |

Random Forest reduced average error by **23–30%** over all classical methods. It outperformed fingerprinting in 70% of individual observations and N-Lateration in 78%.

### 9.4 Key Finding: HMM Redundancy

Analysis revealed that Fingerprinting and HMM produce identical outputs in 97.5% of cases on the Indoor 1 dataset. This indicates that in a static calibration context, HMM essentially replicates Fingerprinting rather than providing independent information — an important insight for future feature engineering.

### 9.5 Adaptive Fusion (Classifier)

An adaptive fusion approach was also tested, where a classifier predicts which method is most reliable at each moment and dynamically switches between algorithms. The selector achieved 58% accuracy — above chance but currently insufficient to outperform pure ML regression.

---

## 10. Technologies Used

| Layer | Technology | Role |
|---|---|---|
| **Radio** | LoRa 868.1 MHz, RFM95W, Adafruit Feather M0 | Emitter hardware |
| **SDR** | USRP B200mini, GNU Radio (RadioConda) | Signal capture and demodulation |
| **Messaging** | ZeroMQ (PUB/SUB) | Data transport between bridge and server |
| **Backend** | Python 3, asyncio, websockets, scipy, numpy | Positioning server and algorithms |
| **Database** | SQLite with WAL mode | Calibration storage and logging |
| **Dashboard** | HTML5, CSS3, JavaScript, SVG, Leaflet/OSM | Real-time visualization |
| **Algorithms** | N-Lateration, K-NN Fingerprinting, HMM Viterbi | Position estimation |
| **Machine Learning** | Random Forest, scikit-learn | Error correction and fusion |
| **GPS** | Equirectangular projection (WGS-84) | Campus mode coordinates |

---

## 11. Repository Structure

```
├── positioning_server.py             # Main server (1788 lines)
│                                     #   ZMQ SUB → 3 algorithms → WebSocket → SQLite
│                                     #   Campus v2 migration, data export
├── usrp_lora_bridge.py              # USRP B200mini bridge (288 lines)
│                                    #   Burst-pattern TDMA detector, PDU builder
├── find_emitter_map.py              # Emitter identification wizard
├── InDoorLora_Dashboard.html         # Real-time web dashboard (2400 lines)
│                                    #   SVG indoor map + Leaflet OSM + RSSI bars
├── indoorlora.db                    # SQLite database (calibration + logs)
│
├── algorithms/
│   ├── __init__.py
│   ├── fp.py                        # K-NN Fingerprinting (legacy reference)
│   ├── hmm.py                       # HMM Viterbi (legacy reference)
│   └── nlat.py                      # N-Lateration (legacy reference)
│
├── data/
│   ├── default/                     # Default radio map (9 pts)
│   ├── M1_ClassRoom_5/              # M1 classroom calibration (23 pts)
│   │   ├── location_info.json       #   Room geometry + anchor positions
│   │   ├── radio_map.json           #   Per-point mean RSSI fingerprints
│   │   ├── training_dataset.csv     #   ML-ready CSV (features + labels)
│   │   └── raw_rssi_log.csv         #   Live position log (40,881 rows)
│   ├── MYRoom_3/                    # Room calibration
│   └── UFR_STGI___Montbéliard_4/    # Campus outdoor calibration (15 pts)
│
├── emertters/
│   ├── E0/E0.ino                    # Emitter 0 (Master) — TX at 0ms offset
│   ├── E1/E1.ino                    # Emitter 1 (Slave) — TX at 100ms offset
│   ├── E2/E2.ino                    # Emitter 2 (Slave) — TX at 200ms offset
│   ├── E3/E3.ino                    # Emitter 3 (Slave) — TX at 300ms offset
│   ├── e4/e4.ino                    # Enhanced emitter with CSMA backoff
│   └── reciver/reciver.ino          # Simple LoRa sniffer (RSSI over Serial)
│
├── fingerprint_maps/
│   ├── index.json                   # Map library index
│   ├── M1 ClassRoom_5.json          # M1 fingerprint map (23 pts, 60 samples each)
│   └── UFR STGI _ Montbéliard_4.json  # Campus fingerprint map (15 pts)
│
├── images/
│   ├── project_overview.png         # Full hybrid architecture diagram
│   ├── gnss_degradation.png         # GNSS degradation validation
│   ├── indoorlora_architecture.png  # IndoorLoRa subsystem diagram
│   ├── classroom_workflow.png       # Classroom workflow and setup
│   ├── algorithms.png               # Algorithm explanations
│   ├── classroom_results.png        # Results table with errors
│   ├── campus_extension.png         # Campus OSM extension
│   ├── decision_engine.png          # Case A/B/C decision engine
│   └── ml_results.png               # Machine learning results
│
├── Hybrid_GNSS_LoRa_Presentation.pdf  # Full presentation (37 slides)
├── .gitignore
└── README.md
```

---

## 12. How to Run

### 12.1 Simulation Mode (No Hardware Required)

```bash
python positioning_server.py --sim
```

This starts the server with `lora_rx_sim.py` generating synthetic RSSI data. Open `InDoorLora_Dashboard.html` in a browser. The dashboard connects to `ws://127.0.0.1:8765` and displays live synthetic positions.

### 12.2 Real Hardware Mode

```bash
# Terminal 1: Positioning server
python positioning_server.py

# Terminal 2: USRP bridge (after deploying LoRa emitters)
python usrp_lora_bridge.py --gain 60

# Terminal 3: Open the dashboard
start InDoorLora_Dashboard.html
```

If emitter IDs are misaligned, use the mapping wizard:
```bash
python find_emitter_map.py
python usrp_lora_bridge.py --map 2:0,0:2   # example remap
```

### 12.3 Calibration Workflow

1. Create or select a location in the dashboard (Set Room/Create Location button)
2. For indoor rooms: set dimensions (e.g., 6m × 8m) and grid step (e.g., 1.5m)
3. For campus: set the GPS reference point, place anchors on the OSM map
4. Select a grid point in the sidebar and click **Start Calibration**
5. Stand at that physical location — 60 packets are recorded automatically (~30 seconds)
6. The point turns green when calibration completes
7. Repeat for all desired grid points
8. The three positioning algorithms become active as soon as calibration data exists

### 12.4 Data Export

Click **Save to Data Folder** to export the current location's calibration data to `data/<name>_<id>/`:
- `location_info.json` — room geometry and anchor positions
- `radio_map.json` — per-point mean RSSI fingerprints
- `training_dataset.csv` — ML-ready CSV for model training
- `raw_rssi_log.csv` — streaming live position log

---

## 13. Test Sites

| Location | Type | Dimensions | Points | Status |
|---|---|---|---|---|
| **M1 ClassRoom** | Indoor room | 6m × 8m | 23 calibrated | ✅ Tested |
| **MY Room** | Indoor room | ~3m × 3m | Partial | ✅ Tested |
| **UFR STGI — Montbéliard** | Campus outdoor | ~193m × 181m | 15 GPS points | ✅ Tested |
| **Fort du Mont-Bart** | Campus preset | — | — | 🗺 Configured |
| **FEMTO-ST Belfort** | Campus preset | — | — | 🗺 Configured |

---

## 14. Key Performance Indicators

| Metric | Value |
|---|---|
| Best indoor error (HMM) | 0.86 m MAE |
| Classroom RMSE (HMM) | 0.99 m |
| Campus area covered | 192.9 m × 181.4 m |
| ML error reduction | 23–30% over classical methods |
| Calibration dataset | 42,000+ observations |
| Anchor coverage | 4/4 stable topology |
| Update rate | 2 Hz per emitter (8 packets/s total) |

---

## 15. Conclusion

IndoorLoRa provides the local positioning layer needed when GNSS becomes weak or unavailable. By combining LoRa radio fingerprinting, geometric N-Lateration, and HMM-based temporal tracking, the system maintains sub-metre indoor accuracy (0.86 m MAE with HMM) and extends to campus-scale outdoor areas with GPS coordinate projection. The hybrid decision engine seamlessly transitions between GNSS, fused, and pure LoRa modes, while the machine learning module (Random Forest) reduces positioning error by an additional 23–30% over classical methods in degraded conditions.

### Future Directions

- Incorporate Channel Frequency Offset (CFO) alongside RSSI for improved ranging accuracy
- Extend to true 3D positioning (Z-axis floor level isolation)
- Automate path-loss parameter adaptation using persistent anchor network feedback
- Improve the adaptive fusion selector with richer feature engineering and confidence thresholds
- Deploy trained Random Forest weights directly onto edge devices

---

## References

- Hoang et al. (2014) — *A Hidden Markov Model for Indoor Tracking*
- LoRa Alliance — *LoRaWAN Specification 1.1*
- Bouchez et al. — UFR STGI / FEMTO-ST positioning research

---

**GitHub:** [https://github.com/AhmedAlmuharaq/GNSS-LoRa-Hybrid-System](https://github.com/AhmedAlmuharaq/GNSS-LoRa-Hybrid-System)  
**Video:** [https://youtu.be/a01kbRdlorE](https://youtu.be/a01kbRdlorE)  
**Contact:** Ahmed AL-MUHARAQ, Malick DIOP, Cynthia AYETOLOU, Oumnia CHIOUIKH  
**Supervisor:** Prof. Philippe CANALDA — FEMTO-ST Institute (DISC), UFR STGI, Université Marie et Louis Pasteur, Montbéliard, France
