## System Workflow Diagram

The following diagram shows how the ESP32-S3 collects Wi-Fi CSI data, processes the signal, performs calibration, and detects movement.

```mermaid
flowchart TD
    A([Power ON]) --> B[Initialize ESP32-S3]
    B --> C[Initialize OLED Display]
    C --> D{BOOT button held?}

    D -- Yes --> E[Clear saved Wi-Fi credentials]
    D -- No --> F[Initialize Improv BLE]
    E --> F

    F --> G[Start BLE Provisioning]
    G --> H[Connect to Wi-Fi]
    H --> I{Wi-Fi connected?}

    I -- No --> J[Handle Improv BLE]
    J --> H
    I -- Yes --> K[Disable Wi-Fi Power Saving]

    K --> L[Enable Promiscuous Mode]
    L --> M[Configure and Start CSI]
    M --> N[Receive CSI Packets]

    N --> O[Extract I and Q Components]
    O --> P[Calculate Signal Amplitude]
    P --> Q[Calculate Packet Variance]
    Q --> R[Update 50-Value Rolling Window]
    R --> S[Calculate Rolling Variance]

    S --> T{Calibration Complete?}

    T -- No --> U[Collect Baseline Samples]
    U --> V{1000 CSI Packets Received?}
    V -- No --> N
    V -- Yes --> W[Calculate Baseline]

    W --> X[Compare Current Variance with Threshold]
    T -- Yes --> X

    X --> Y{Threshold Crossed?}
    Y -- Yes --> Z[Motion Detected]
    Y -- No --> AA[Idle State]

    Z --> AB[Update OLED Display]
    AA --> AB

    AB --> AC[Update Packet Counter]
    AC --> AD[Handle BLE and UDP Traffic]
    AD --> N
```

### Main Processing Flow

1. **Initialization:** Starts the ESP32-S3, OLED and BLE service.
2. **Wi-Fi Connection:** Connects using saved credentials or BLE provisioning.
3. **CSI Collection:** Receives wireless signal information.
4. **Signal Processing:** Extracts I/Q values and calculates amplitude and variance.
5. **Calibration:** Establishes a baseline from initial measurements.
6. **Motion Detection:** Compares current variance against the detection threshold.
7. **Output:** Displays MOTION or IDLE on the OLED.

### Motion Detection Logic

The project uses the following condition:

```cpp
motion = currentVar > (baseline * 1.5f + 5.0f);
```

If the current variance crosses the threshold, the display shows `MOTION`. Otherwise, it shows `IDLE`.
