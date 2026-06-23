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

**Supervisor:** Prof. Philippe CANALDA — FEMTO-ST Institute (DISC)

---

## YouTube Demo

[![InDoorLora Demo](images/indoorlora_architecture.png)](https://youtu.be/a01kbRdlorE)

**Watch the full demonstration:** [https://youtu.be/a01kbRdlorE](https://youtu.be/a01kbRdlorE)

The video shows the real-time dashboard in action — indoor SVG room mode, campus OpenStreetMap overlay, all three positioning algorithms running simultaneously, and live calibration.

---

## 1. Problem Statement

GNSS works well in open outdoor areas. Near buildings and inside structures, satellite signals are attenuated and reflected, causing rapid degradation or total loss of positioning. This breaks the continuity required for IoT applications such as asset tracking, emergency response, and smart building management.

![GNSS Degradation](images/gnss_degradation.png)

The system solves this problem with a hybrid architecture that combines GNSS for outdoor environments and LoRa-based positioning as a local fallback when satellite coverage is unavailable.

---

## 2. System Overview

The complete system comprises four layers:

- **GNSS subsystem** — outdoor satellite-based positioning
- **IndoorLoRa subsystem** — local positioning using LoRa radio signals
- **Decision engine** — selects between GNSS, hybrid, or pure LoRa mode based on satellite availability
- **Real-time dashboard** — visualises positions, signal data, and algorithm outputs in the browser

A machine learning module (Random Forest) was also studied to correct positioning errors in degraded GNSS conditions, reducing average error by 23–30% over classical methods.

---

## 3. IndoorLoRa Subsystem

![IndoorLoRa Architecture](images/indoorlora_architecture.png)

The IndoorLoRa subsystem works in four stages:

**1. Hardware deployment.** Four LoRa anchor nodes (E0–E3) are placed at known positions. Each anchor transmits a beacon at 868.1 MHz using a TDMA scheme (500 ms cycle) to avoid collisions. The system supports both indoor rooms with local coordinates and campus areas with GPS coordinates.

**2. Signal reception.** A USRP B200mini software-defined radio captures the LoRa signals. GNU Radio demodulates the packets and extracts the RSSI from each anchor.

**3. Processing.** RSSI measurements are forwarded over ZeroMQ to a Python positioning server. The server runs three positioning algorithms in parallel and stores calibration data and logs in SQLite.

**4. Web dashboard.** A real-time HTML dashboard displays the room layout, anchor positions, calibration grid, RSSI bar charts, and live position estimates from each algorithm.

---

## 4. Classroom Experiment

![Classroom Workflow](images/classroom_workflow.png)

The system was tested in an **M1 classroom** at UFR STGI:

- Room size: approximately 6 m × 8 m
- Four LoRa anchors placed near the corners
- 23 calibrated reference points on a regular grid
- 60 RSSI packets recorded per anchor at each reference point

The goal was to build a radio fingerprint map and compare the accuracy of three positioning algorithms.

---

## 5. Positioning Algorithms

![Positioning Algorithms](images/algorithms.png)

Three methods were implemented and compared:

### N-Lateration
Converts RSSI to distance using a log-distance path loss model, then solves for position via weighted least-squares on anchor geometry. No calibration required, but sensitive to RSSI noise and indoor multipath.

### Fingerprinting
Each reference point stores its RSSI signature vector during calibration:

```
P_i = (x_i, y_i)          →   r_i = [RSSI_E0, RSSI_E1, RSSI_E2, RSSI_E3]
```

During live positioning, the current RSSI vector is compared with the stored radio map using KNN (K=3) with inverse-distance weighted averaging.

### HMM Viterbi
A Hidden Markov Model with a physics-based transition matrix built from physical distances between grid points. The Viterbi algorithm tracks the most probable state sequence, smoothing the trajectory and rejecting outliers.

---

## 6. Classroom Results

![Classroom Results](images/classroom_results.png)

| Method | MAE (m) | RMSE (m) | Median (m) | P95 (m) |
|---|---:|---:|---:|---:|
| Raw N-Lateration | 1.52 | 1.74 | 1.30 | 3.14 |
| Smoothed N-Lateration | 1.39 | 1.56 | 1.27 | 2.59 |
| Fingerprinting | 0.97 | 1.14 | 0.89 | 1.98 |
| HMM Viterbi | 0.86 | 0.99 | 0.80 | 1.67 |

N-Lateration has the highest error because RSSI-to-distance conversion is unstable indoors. Fingerprinting improves accuracy by relying on the calibrated radio map. HMM gives the best result by adding temporal consistency.

---

## 7. Campus Extension

![Campus Extension](images/campus_extension.png)

The system was extended from the classroom to the UFR STGI campus:

- Classroom fingerprints use local coordinates: P_i = (x_i, y_i)
- Campus anchors and fingerprints use GPS coordinates: P_i = (lat_i, lng_i)
- Anchors are placed on OpenStreetMap with draggable markers
- Calibration points added by GPS or manual map click
- Campus area: approximately 192.9 m × 181.4 m

---

## 8. Hybrid Decision Engine

![Decision Engine](images/decision_engine.png)

The decision engine selects the positioning mode based on GNSS availability:

- **Case A — GNSS GOOD** (sat ≥ 4, DOP ≤ 2): Full trust in GNSS.
- **Case B — GNSS DEGRADED** (1 ≤ sat < 4 or high DOP): GNSS and LoRa are fused. Machine learning corrects the fused position.
- **Case C — GNSS DENIED** (sat = 0): Pure LoRa positioning using Fingerprinting and HMM.

---

## 9. Machine Learning Enhancement

![Machine Learning Results](images/ml_results.png)

After comparing five regression models (Linear, Ridge, Decision Tree, Random Forest, Gradient Boosting), **Random Forest** was selected as the best trade-off between accuracy, robustness, and interpretability.

| Method | Avg. Error (m) |
|---|---:|
| N-Lateration | 2.22 |
| Fingerprinting | 2.00 |
| HMM | 2.00 |
| **ML Random Forest** | **1.54** |

The Indoor 1 dataset contains approximately 42,000 observations. Random Forest reduced error by 23–30% over all classical methods and outperformed fingerprinting in 70% of individual observations.

---

## 10. Technologies Used

| Layer | Technology |
|---|---|
| Radio | LoRa 868.1 MHz, RFM95W |
| SDR | USRP B200mini, GNU Radio |
| Messaging | ZeroMQ |
| Backend | Python, SQLite |
| Dashboard | HTML, JavaScript, Leaflet / OpenStreetMap |
| Algorithms | N-Lateration, K-NN Fingerprinting, HMM Viterbi |
| ML | Random Forest |

---

## 11. Repository Structure

```
├── positioning_server.py          Python server (ZMQ + WebSocket + 3 algorithms)
├── usrp_lora_bridge.py            USRP B200mini LoRa bridge
├── find_emitter_map.py            Emitter identification wizard
├── InDoorLora_Dashboard.html      Real-time web dashboard
├── algorithms/                    Legacy algorithm modules (fp.py, hmm.py, nlat.py)
├── data/                          Calibration data, radio maps, training datasets
├── emertters/                     Arduino sketches (E0-E3 emitters + receiver)
├── fingerprint_maps/              Exported fingerprint map JSON files
├── images/                        Presentation slides and diagrams
├── Hybrid_GNSS_LoRa_Presentation.pdf
└── README.md
```

---

## 12. How to Run

The system is designed for a specific hardware setup: LoRa anchor nodes, USRP B200mini SDR, and a GNU Radio environment. The Python server can be started in simulation mode for testing:

```bash
python positioning_server.py --sim
```

Open `InDoorLora_Dashboard.html` in a browser to view the dashboard with synthetic data.

For real hardware, start the server without `--sim` and run `usrp_lora_bridge.py` to forward USRP data into the processing pipeline.

---

## 13. Conclusion

IndoorLoRa provides the local positioning layer needed when GNSS becomes weak or unavailable. By combining LoRa radio fingerprinting, geometric N-Lateration, and HMM-based temporal tracking, the system maintains sub-metre indoor accuracy and extends to campus-scale outdoor areas. The hybrid decision engine and machine learning module together enable continuous positioning across the full outdoor-to-indoor transition.

---

**GitHub:** [https://github.com/AhmedAlmuharaq/GNSS-LoRa-Hybrid-System](https://github.com/AhmedAlmuharaq/GNSS-LoRa-Hybrid-System)  
**Video:** [https://youtu.be/a01kbRdlorE](https://youtu.be/a01kbRdlorE)
