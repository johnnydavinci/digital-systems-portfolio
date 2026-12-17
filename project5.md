# Week 1 – System Design and Environment Setup

## 1. Selected Audio Application & Main DSP Functions

### Selected Application: Real-Time Audio Equalizer
The chosen application is a **real-time audio equalizer** that captures live sound from a digital MEMS microphone, adjusts frequency bands (low/bass, mid, and high)using digital filters and band gains, and outputs the equalized audio continuously[cite: 1, 2].

### Main DSP Functions Required
* **Sample Format & Channel Conditioning:** Extracting valid PCM audio samples from incoming I²S DMA buffers and converting bit depths/channel layouts cleanly without overflow[cite: 2, 3].
* **Digital Filtering (Band Splitting / Shaping):** Implementing digital filters—such as biquad peaking/shelving filters or low-pass/band-pass/high-pass filter stages—to isolate and shape bass, midrange, and treble frequencies[cite: 2].
* **Band Gain Control & Summing:** Applying configurable gain factors to each frequency band and summing the weighted signals into a single output stream[cite: 2].
* **Saturation / Clipping Protection:** Limiting output sample amplitudes to prevent harsh digital wrap-around or distortion when multiple bands are boosted[cite: 2].
* **Real-Time Block / Ring Buffering:** Managing DMA input/output buffers continuously so DSP calculations finish within the sampling block period without underruns or overruns[cite: 2].

---

## 2. System Design

### Hardware Components
* **Microcontroller:** **ESP32** (dual-core Xtensa LX6 up to 240 MHz, built-in hardware I²S peripherals with DMA, UART/USB serial, and GPIO)[cite: 2, 3].
* **Microphone:** **I²S Digital MEMS Microphone** (e.g., **INMP441**, 3.3V supply, outputting digital audio over I²S)[cite: 2, 3].
* **DAC / Amplifier:** **MAX98357A** I²S Class-D mono audio amplifier (receives digital I²S audio and drives a speaker directly)[cite: 2, 3].
* **Speaker:** Small **4 Ω / 8 Ω** loudspeaker connected to `SPK+` and `SPK−` on the MAX98357A[cite: 2, 3].

### System Block Diagram & Audio Signal Flow

```text
+--------------------+         I2S (SCK, WS, SD)         +-------------------------+
|   MEMS Microphone  | --------------------------------> |                         |
|     (INMP441)      |      Digital Audio Samples        |          ESP32          |
+--------------------+                                   |                         |
                                                         |  DMA RX -> DSP Buffer   |
+--------------------+                                   |   -> Equalizer DSP      |
|  Onboard / External|                                   |      (Filters & Gain)   |
|     LED (GPIO)     | <---- GPIO Blink / Status ----  |   -> DSP Buffer -> DMA  |
+--------------------+                                   |                         |
                                                         +------------+------------+
+--------------------+         SPK+ / SPK-               +------------+------------+
|      Speaker       | <-------------------------------- |       MAX98357A         |
|     (4 ohm / 8 ohm) |      Amplified Analog Signal      | (I2S DAC + Class-D Amp) |
+--------------------+                                   +-------------------------+
```

### Hardware Interfaces & Microcontroller Resources

| Interface / Resource | ESP32 Allocation | Connected Component & Purpose |
| :--- | :--- | :--- |
| **I²S Bus (RX & TX)** | Shared `BCLK` (`GPIO 26`) & `WS`/`LRC` (`GPIO 25`), `DIN` (`GPIO 33`), `DOUT` (`GPIO 22`) | Captures digital audio from the microphone and transmits processed samples to the MAX98357A[cite: 2, 3]. |
| **DMA Controller** | ESP32 I²S DMA descriptors/buffers | Transfers audio blocks asynchronously between hardware I²S and RAM while the CPU runs DSP[cite: 2, 3]. |
| **GPIO** | Built-in LED pin (e.g., `GPIO 2`) + control/status pins | Drives the LED verification test and board status indicators[cite: 1, 2]. |
| **UART / USB Serial** | USB-to-UART bridge (`115200` baud for logs/debug) | Handles sketch flashing, serial monitor diagnostics, and test output[cite: 1, 3]. |
| **CPU & SRAM** | Dual-core CPU + internal SRAM | Runs audio buffering, equalizer filter math, and gain calculations in real time[cite: 2]. |
| **Power Rails** | `3V3` (Mic), `5V`/`VIN` (MAX98357A), common `GND` | Supplies regulated 3.3V to the MEMS mic and power to the Class-D amplifier stage[cite: 3]. |

---

## 3. Microcontroller Verification (LED Blinking Program)

### Blink Sketch (`led_blink.ino`)
```cpp
// Use LED_BUILTIN if defined by the board package, or set to GPIO 2 for standard ESP32 dev boards
#ifndef LED_BUILTIN
  #define LED_BUILTIN 2
#endif

const unsigned long blinkIntervalMs = 500;

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.println("ESP32 LED verification started.");
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.println("LED ON");
  delay(blinkIntervalMs);

  digitalWrite(LED_BUILTIN, LOW);
  Serial.println("LED OFF");
  delay(blinkIntervalMs);
}
```
## Week 1 – Hardware Focus & Setup Summary
During Week 1, work focused primarily on the hardware side of the ESP32 audio system—including hardware preparation, soldering, and completing the physical hardware setup and initial verification.

Hardware & Soldering: Prepared and soldered connections for the audio hardware components (such as the I²S microphone, amplifier/speaker hardware, and header/pin connections) for reliable circuit assembly.

Hardware Setup Completed: Completed the physical hardware wiring and bench setup for the ESP32 and audio peripherals, establishing a clean foundation for I²S audio bring-up and testing.


# Week 2 – Audio Acquisition and Playback

## Overview
This week focused on building a real-time I²S audio acquisition and playback pipeline on the **ESP32** using the `ESP_I2S` library at a **16 kHz** sampling rate. An **INMP441** digital MEMS microphone was used for audio input, and a **MAX98357A** Class-D amplifier driving a speaker was configured on a shared I²S clock bus for audio output.

---

## 1. Hardware Wiring & Pin Configuration

Both the INMP441 microphone and MAX98357A amplifier share the ESP32 bit clock (`BCLK`/`SCK`) and word select (`WS`/`LRC`) lines, while using separate serial data pins for full-duplex operation:

| ESP32 GPIO | INMP441 Microphone | MAX98357A Amplifier | Signal Role |
| :--- | :--- | :--- | :--- |
| **GPIO 26** | `SCK` | `BCLK` | Shared Bit Clock |
| **GPIO 25** | `WS` | `LRC` | Shared Word Select (LRCLK) |
| **GPIO 33** | `SD` | — | I²S Data Input (`DIN`, Mic → ESP32) |
| **GPIO 22** | — | `DIN` | I²S Data Output (`DOUT`, ESP32 → Amp) |
| **3V3** | `VDD` | — | 3.3V Regulated Power (Mic only) |
| **5V / VIN** | — | `VIN` | 5V Amplifier Power |
| **GND** | `GND`, `L/R` | `GND` | Common Ground & Left-Channel Select |

---

## Part I – I²S Audio Input (Microphone Verification)

To verify audio capture independently before connecting playback, the INMP441 microphone was configured in 32-bit standard I²S mode at 16 kHz (Left channel selected by tying `L/R` to `GND`). Audio samples were read into a buffer and peak amplitude values were printed to the Serial Monitor at `115200` baud.

```cpp
#include <ESP_I2S.h>

#define MIC_BCLK  26  // Connects to SCK on INMP441
#define MIC_WS    25  // Connects to WS on INMP441
#define MIC_DIN   33  // Connects to SD on INMP441

const int sampleRate = 16000;
const int bufferSamples = 512;
int32_t samples[bufferSamples];

I2SClass i2s;

void setup() {
  Serial.begin(115200);
  // setPins(BCLK, WS, DOUT, DIN, MCLK) -> DOUT disabled (-1) for input-only test
  i2s.setPins(MIC_BCLK, MIC_WS, -1, MIC_DIN);

  if (!i2s.begin(I2S_MODE_STD, sampleRate, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println("ERROR: Failed to initialize I2S microphone!");
    while (1);
  }
  Serial.println("Microphone ready. Speak or clap near the mic.");
}

void loop() {
  size_t bytesRead = i2s.readBytes((char *)samples, sizeof(samples));
  int samplesRead = bytesRead / sizeof(int32_t);

  if (samplesRead > 0) {
    int32_t peak = 0;
    for (int i = 0; i < samplesRead; i++) {
      int32_t val = abs(samples[i] >> 14); // Scale 32-bit frame for readable output
      if (val > peak) peak = val;
    }
    Serial.println(peak);
  }
}
```

### Verification Result
* **Status:** Working.
* **Observation:** Serial Monitor output started near `0` in silence and spiked cleanly into the `7,000`–`28,000` range when speaking or clapping near the microphone. This confirmed that the 3.3V supply, shared clocks (`GPIO 25`, `GPIO 26`), and microphone data line (`GPIO 33`) operated properly.

---

## Part II – I²S Audio Output & Hardware Malfunction Diagnosis

The speaker was connected to `SPK+` and `SPK−` on the MAX98357A amplifier board, with `DIN` wired to `GPIO 22` and clocks shared on `GPIO 25`/`26`.

### Issue Encountered: Speaker / Amplifier Hardware Malfunction
* **Symptom:** No sound was produced from the physical speaker during both direct 500 Hz tone generation tests and full-duplex microphone passthrough.
* **Troubleshooting & Isolation:**
  1. Confirmed active I²S clocks (`GPIO 25` and `GPIO 26`) via the verified working microphone on the same bus.
  2. Verified power (`VIN` / `GND`), shutdown pin (`SD` not grounded), and data wiring (`GPIO 22` → `DIN`).
  3. Confirmed valid digital audio samples were being captured and processed by the ESP32 by streaming the live audio buffer to a host PC (detailed in the workaround section below).
* **Conclusion:** The fault was isolated to a **hardware malfunction in the speaker / MAX98357A output stage**. The original hardware I²S playback code was retained for use with replacement output hardware, and a USB Serial-to-PC speaker bridge was implemented to verify continuous live playback.

---

## Part III – Original ESP32 Microphone-to-Speaker Code (Hardware I²S Output)

This standalone full-duplex ESP32 sketch reads 32-bit stereo DMA buffers from the INMP441 microphone and transfers them directly to the MAX98357A amplifier on `GPIO 22`. Continuous serial printing is disabled inside `loop()` to prevent buffer underruns, latency, and distortion.

```cpp
#include <ESP_I2S.h>

// Shared clock pins (connected to BOTH the Microphone and MAX98357A)
#define I2S_BCLK  26  // Mic SCK  + MAX98357A BCLK
#define I2S_WS    25  // Mic WS   + MAX98357A LRC

// Separate data pins
#define I2S_DOUT  22  // ESP32 -> MAX98357A DIN (Hardware speaker output)
#define I2S_DIN   33  // Mic SD -> ESP32 (Microphone input)

const int sampleRate = 16000;
const int framePairs = 256; // 256 stereo frames per DMA block (~16 ms)

int32_t rxBuffer[framePairs * 2]; // 32-bit stereo buffer (Left + Right slots)

I2SClass i2s;

void setup() {
  Serial.begin(115200);

  // Configure full-duplex I2S: (BCLK, WS, DOUT, DIN, MCLK)
  i2s.setPins(I2S_BCLK, I2S_WS, I2S_DOUT, I2S_DIN);

  if (!i2s.begin(I2S_MODE_STD, sampleRate, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO)) {
    Serial.println("ERROR: Failed to initialize I2S!");
    while (1);
  }
}

void loop() {
  size_t bytesRead = i2s.readBytes((char *)rxBuffer, sizeof(rxBuffer));
  int wordsRead = bytesRead / sizeof(int32_t);

  if (wordsRead > 0) {
    // Copy Left channel (INMP441 with L/R tied to GND) to both Left and Right output slots
    for (int i = 0; i < wordsRead; i += 2) {
      int32_t micSample = rxBuffer[i];
      rxBuffer[i]     = micSample; // Left speaker slot
      rxBuffer[i + 1] = micSample; // Right speaker slot
    }

    // Continuous DMA-backed output to MAX98357A
    i2s.write((uint8_t *)rxBuffer, bytesRead);
  }
}
```

---

## Workaround – Live Playback via Computer Speakers (USB Serial Bridge)

To verify real-time audio quality while the hardware speaker/amplifier is malfunctioning, the ESP32 firmware was extended to keep driving the hardware I²S output (`GPIO 22`) while simultaneously streaming 16-bit mono PCM audio over USB Serial at **921600 baud** to a Python receiver on the PC.

### 1. ESP32 Workaround Firmware (Dual Hardware I²S + USB PCM Stream)

```cpp
#include <ESP_I2S.h>

#define I2S_BCLK  26  // Mic SCK  + MAX98357A BCLK
#define I2S_WS    25  // Mic WS   + MAX98357A LRC
#define I2S_DOUT  22  // ESP32 -> MAX98357A DIN (Hardware speaker output)
#define I2S_DIN   33  // Mic SD -> ESP32 (Microphone input)

const int sampleRate = 16000;
const int framePairs = 256;

int32_t rxBuffer[framePairs * 2]; // 32-bit stereo frames from microphone
int16_t pcBuffer[framePairs];     // 16-bit mono PCM stream for PC speaker

I2SClass i2s;

void setup() {
  // 921600 baud provides sufficient bandwidth for 16 kHz 16-bit PCM (32 KB/s)
  Serial.begin(921600);

  i2s.setPins(I2S_BCLK, I2S_WS, I2S_DOUT, I2S_DIN);

  if (!i2s.begin(I2S_MODE_STD, sampleRate, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO)) {
    while (1);
  }
}

void loop() {
  size_t bytesRead = i2s.readBytes((char *)rxBuffer, sizeof(rxBuffer));
  int wordsRead = bytesRead / sizeof(int32_t);

  if (wordsRead > 0) {
    int outCount = 0;

    for (int i = 0; i < wordsRead; i += 2) {
      int32_t micSample = rxBuffer[i]; // Left channel (L/R tied to GND)
      int32_t boosted = micSample << 1;

      // 1. Keep hardware I2S output active on GPIO 22
      rxBuffer[i]     = boosted;
      rxBuffer[i + 1] = boosted;

      // 2. Extract upper 16 bits as signed 16-bit PCM for PC playback
      pcBuffer[outCount++] = (int16_t)(boosted >> 16);
    }

    i2s.write((uint8_t *)rxBuffer, bytesRead);
    Serial.write((uint8_t *)pcBuffer, outCount * sizeof(int16_t));
  }
}
```

### 2. Host PC Python Receiver (`pc_speaker.py`)

```python
import serial
import sounddevice as sd

PORT = "COM5"        # ESP32 USB Serial port
BAUD = 921600        # Must match Serial.begin(921600) in ESP32 sketch
SAMPLE_RATE = 16000  # 16 kHz sampling rate
BLOCK_SIZE = 256     # 256 samples per block (512 bytes)

ser = serial.Serial(PORT, BAUD, timeout=1)
ser.reset_input_buffer()

print(f"Streaming ESP32 microphone from {PORT} to PC speakers... Press Ctrl+C to stop.")

try:
    with sd.RawOutputStream(samplerate=SAMPLE_RATE, blocksize=BLOCK_SIZE, channels=1, dtype='int16') as stream:
        while True:
            raw_bytes = ser.read(BLOCK_SIZE * 2)
            if len(raw_bytes) == BLOCK_SIZE * 2:
                stream.write(raw_bytes)
except KeyboardInterrupt:
    print("\nStopped.")
finally:
    ser.close()
```

### 3. Setup & Execution Instructions (Windows)
1. **Install Python Dependencies:** Open Command Prompt and install `pyserial` and `sounddevice` using the Python launcher:
   ```cmd
   py -m pip install pyserial sounddevice
   ```
2. **Upload ESP32 Firmware:** Flash the workaround sketch via Arduino IDE. If uploading fails with a port-busy error, stop any running Python script (`Ctrl + C`) first.
3. **Close Arduino Serial Monitor:** Close the Serial Monitor tab in Arduino IDE after uploading. (Opening Serial Monitor at `115200` baud displays garbled binary characters because the ESP32 is transmitting raw PCM bytes at `921600` baud, and keeping it open blocks Python from accessing `COM5`.)
4. **Create and Run `pc_speaker.py`:** Save the Python script as `pc_speaker.py` and launch it from Command Prompt:
   ```cmd
   py pc_speaker.py
   ```
5. **Verify Live Audio:** Confirm Command Prompt displays `Streaming ESP32 microphone from COM5 to PC speakers...` and speak into the INMP441 microphone to hear live playback through the computer's speakers or headphones.

---

## Results & Summary
* **Verified I²S Acquisition:** Successfully captured continuous 16 kHz, 32-bit audio frames from the INMP441 microphone using DMA block buffering.
* **Verified End-to-End Playback:** Live voice playback was confirmed through the PC speaker workaround with low latency, proving the ESP32 acquisition and buffering pipeline is ready for Week 3 digital filtering once the speaker/MAX98357A hardware is replaced.

<!-- Add screenshots below before committing -->
<!-- ![Serial Monitor Mic Test](images/mic_serial_monitor.png) -->
<!-- ![PC Speaker Bridge Running](images/pc_speaker_cmd.png) -->


---

## Week 3 – Bass Equalizer (Digital Filtering)

**Source code:** [bass_eq.ino](source/project5/bass_eq.ino) · [record.py](source/project5/record.py)

### 1. What the system does

The ESP32 takes live sound from an INMP441 microphone, removes power-line hum, and changes only the **bass** (below about 200 Hz) with a knob. The knob goes from **−12 dB (bass cut)** to **+12 dB (bass boost)**, and the middle position is flat (0 dB). The result goes to the MAX98357A amplifier, and it can also be streamed to a PC to plot or record.

```
INMP441 mic ──I²S0──► ESP32 ──I²S1──► MAX98357A ──► speaker
                        │
   Knob (GPIO 34) ──ADC─┘ ──USB──► PC (Serial Plotter or record.py → WAV files)
```

### 2. Wiring

| Part | Pin | ESP32 |
|---|---|---|
| INMP441 | VDD / GND | 3V3 / GND |
| | L/R | GND (mic sends on the left slot) |
| | SCK / WS / SD | GPIO 14 / 13 / 32 |
| MAX98357A | VIN / GND | 5V / GND |
| | BCLK / LRC / DIN | GPIO 26 / 25 / 22 |
| Potentiometer 10 kΩ | outer pins | 3V3 and GND |
| | wiper (middle) | GPIO 34 (ADC1) |

The mic and the amp each use their **own I²S port** (I2S0 for input, I2S1 for output).

### 3. Settings at the top of the code

| Setting | Value | Meaning |
|---|---|---|
| `SAMPLE_RATE` | 16000 | fs = 16 kHz, so audio up to 8 kHz (Nyquist) |
| `BLOCK_SIZE` | 128 | Samples per block: 128 ÷ 16,000 = **8 ms** per block |
| `BASS_FC` | 200 Hz | Corner frequency of the bass shelf |
| `MAX_GAIN_DB` | 12 | Knob range: −12 to +12 dB |
| `VOLUME` | 2.0 | Output gain (the mic signal is quiet) |
| `HUM_FREQ`, `HUM_NOTCHES` | 60 Hz, 10 | Removes hum at 60, 120, … 600 Hz |
| `RECORD_MODE` | 0 or 1 | 0 = Serial Plotter, 1 = stream audio to the PC |

### 4. Buffers (stored in SRAM)

| Buffer | Size | Purpose |
|---|---|---|
| `inBuf[128]` | 128 × 4 B = 512 B | One block of 32-bit mic samples (mono) |
| `outBuf[256]` | 128 × 2 × 4 B = 1024 B | Output block, left + right |
| `recBuf[256]` | 128 × 2 × 2 B = 512 B | 16-bit original + EQ samples sent to the PC |

* Each block is 8 ms of audio, so the ESP32 must finish processing it **within 8 ms**.
* 16,000 ÷ 128 = **125 blocks per second**.

### 5. I²S and DMA – `setupI2S()`

* Creates an I²S channel in **master** mode, so the ESP32 makes the clocks (BCLK and WS).
* `dma_desc_num = 4` and `dma_frame_num = 128`: the driver uses **4 DMA buffers of 128 samples**. DMA moves the samples between I²S and RAM **without the CPU**, so the CPU is free to run the filters.
* **Mic:** 32-bit, mono, **left slot**, because the L/R pin is tied to GND.
* **Amp:** 32-bit, stereo, so the same sample is sent to both left and right.
* Bit clock: BCLK = fs × bits × slots = 16,000 × 32 × 2 = **1.024 MHz**.

### 6. The biquad filter – `struct Biquad`

Every filter in the project is the same **2nd-order IIR (biquad)** structure:

```
y[n] = b0·x[n] + b1·x[n−1] + b2·x[n−2] − a1·y[n−1] − a2·y[n−2]
```

* `process()` runs this equation for one sample. That's **5 multiply-accumulate (MAC) operations**.
* It remembers two past inputs (`x1`, `x2`) and two past outputs (`y1`, `y2`).
* Only the 5 coefficients change from one filter type to another. They come from the standard **RBJ Audio EQ Cookbook** formulas:

| Function | Filter type | Used for |
|---|---|---|
| `lowShelf(fc, gainDb)` | Low-shelf | **The bass EQ**: boosts or cuts everything below fc, leaves the rest |
| `notch(fc, q)` | Notch | **Hum removal**: removes one narrow frequency |
| `lowPass(fc)` | Low-pass | Plot meter: measures the bass part |
| `highPass(fc)` | High-pass | Plot meter: measures the treble part |

### 7. The knob – `readKnobDb()`

```
analogRead(34): 0 … 4095   →   (raw / 4095 × 2 − 1) × 12   →   −12 … +12 dB
```

* Knob fully left: −12 dB. Middle: 0 dB (flat). Fully right: +12 dB.
* The knob is read **once per block** (every 8 ms), not every sample, to save CPU time.
* The coefficients are recalculated **only when the knob moves more than 0.5 dB**.

### 8. Cleaning the input – `cleanInput()`

1. **DC blocker:** `y = x − x[n−1] + 0.995·y[n−1]` removes the constant offset from the mic.
2. **10 notch filters** remove 60 Hz mains hum and its harmonics (120, 180, … 600 Hz). Each notch is very narrow (Q = 30), so the music around it is kept.

This runs **before** the EQ. Otherwise a bass boost would also boost the 60 Hz hum, because 60 Hz is a bass frequency.

### 9. Main loop – one block every 8 ms

1. **Read** 128 samples from the mic (`i2s_channel_read`). DMA has already filled them.
2. **Check the knob.** If it moved, update the bass EQ coefficients.
3. **For each sample:**
   * `>> 8` takes the 24-bit sample out of the 32-bit word, and `÷ 8388608` (2²³) scales it to −1.0 … +1.0.
   * `cleanInput()` removes the DC offset and hum.
   * `bassEQ.process()` applies the bass EQ.
   * Multiply by `VOLUME`, then **clip** to ±1.0 (`constrain`) so the value can't overflow.
   * Convert back to 32-bit and copy the sample into the **left and right** output slots.
4. **Write** the block to the amp (`i2s_channel_write`). DMA plays it.
5. **Send to the PC:**
   * `RECORD_MODE 0`: every 200 ms, print the RMS level of 4 signals for the **Serial Plotter**.
   * `RECORD_MODE 1`: send the raw audio block (2 sync bytes + 512 bytes) at 921600 baud for `record.py`.

### 10. Proving that only the bass changes (Serial Plotter)

The plotter shows 4 lines:

| Line | Meaning |
|---|---|
| `Orig_bass` / `EQ_bass` | Bass level before and after the EQ |
| `Orig_treble` / `EQ_treble` | Treble level (above 1 kHz) before and after the EQ |

When the knob turns, **the bass lines separate and the treble lines stay together**. That shows the EQ changes only the bass and isn't just a volume control.

### 11. Recording to the PC – `record.py`

* The audio is 16 kHz × 2 channels × 2 bytes = **64 KB/s**, which is too fast for 115200 baud, so record mode uses **921600 baud**.
* Every block starts with the sync bytes `0xA5 0x5A`, so Python can find where each block begins.
* Run `python record.py COM3 20` (port, seconds). It saves:
  * `original.wav`: before the EQ
  * `equalized.wav`: after the EQ
  * `compare.wav`: stereo, left = original, right = EQ

### 12. Problems found and fixed

| Problem | Cause | Fix |
|---|---|---|
| Loud buzzing in the recordings | 60 Hz mains hum (strongest at 60, 120, 180 Hz), made worse by the bass boost | DC blocker + 10 notch filters before the EQ. The hum dropped to about a tenth of its original level |
| Mic worked only with the laptop charger plugged in (all zeros on battery) | The INMP441 **L/R pin was not solidly connected to GND**, so the mic switched to the right slot | Wired L/R firmly to GND |
| "Access is denied" on COM3 | The Arduino Serial Monitor or Plotter was still holding the port | Close the Arduino IDE before running `record.py` |
| Plotter showed less than a second | The plotter keeps only 50 points | Average each point over 25 blocks (200 ms), giving about 10 s on screen |

### 13. Links to the course theory

* **Sampling:** fs = 16 kHz, Nyquist limit 8 kHz.
* **I²S:** BCLK, WS (left/right), SD; the mic's L/R pin selects the slot.
* **DMA:** moves the audio blocks while the CPU runs the filters.
* **Block processing:** 128-sample buffers, 8 ms deadline, 125 blocks per second.
* **DSP:** biquad IIR filters, 5 MACs per sample per filter; the ESP32's single-precision FPU handles the float math.
