// ELIC 329 - Project 5: ESP32 Bass Equalizer
// INMP441 mic -> ESP32 (hum filter + bass EQ) -> MAX98357A amp
// Knob on GPIO34 sets bass gain from -12 dB to +12 dB.

#include <Arduino.h>
#include <math.h>
#include "driver/i2s_std.h"

// ---------- Settings ----------
#define RECORD_MODE   0          // 0 = Serial Plotter, 1 = send audio to PC (record.py)

#define SAMPLE_RATE   16000      // fs
#define BLOCK_SIZE    128        // samples per block (8 ms)

#define MIC_BCLK      GPIO_NUM_14
#define MIC_WS        GPIO_NUM_13
#define MIC_SD        GPIO_NUM_32
#define AMP_BCLK      GPIO_NUM_26
#define AMP_LRC       GPIO_NUM_25
#define AMP_DIN       GPIO_NUM_22
#define POT_PIN       34

#define BASS_FC       200.0f     // bass corner frequency
#define MAX_GAIN_DB   12.0f      // knob range +/-12 dB
#define VOLUME        2.0f       // output gain

#define HUM_FREQ      60.0f      // mains hum
#define HUM_NOTCHES   10         // remove 60, 120, ... 600 Hz
#define HUM_Q         30.0f      // notch width

#define TREBLE_FC     1000.0f    // treble meter (plot only)
#define PLOT_BLOCKS   25         // one plot point every 200 ms

// ---------- Buffers ----------
int32_t inBuf[BLOCK_SIZE];         // mono input, 512 B
int32_t outBuf[BLOCK_SIZE * 2];    // stereo output, 1024 B
int16_t recBuf[BLOCK_SIZE * 2];    // record: original + EQ

i2s_chan_handle_t rxHandle, txHandle;

// ---------- Biquad filter ----------
struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  float x1 = 0, x2 = 0, y1 = 0, y2 = 0;

  float process(float x) {
    float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1; x1 = x;
    y2 = y1; y1 = y;
    return y;
  }

  void set(float nb0, float nb1, float nb2, float na0, float na1, float na2) {
    b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0;
    a1 = na1 / na0; a2 = na2 / na0;
  }

  void lowShelf(float fc, float gainDb) {
    float A = powf(10.0f, gainDb / 40.0f);
    float w0 = 2.0f * PI * fc / SAMPLE_RATE;
    float c = cosf(w0);
    float k = 2.0f * sqrtf(A) * sinf(w0) / sqrtf(2.0f);
    set(A * ((A + 1) - (A - 1) * c + k),
        2 * A * ((A - 1) - (A + 1) * c),
        A * ((A + 1) - (A - 1) * c - k),
        (A + 1) + (A - 1) * c + k,
        -2 * ((A - 1) + (A + 1) * c),
        (A + 1) + (A - 1) * c - k);
  }

  void notch(float fc, float q) {
    float w0 = 2.0f * PI * fc / SAMPLE_RATE, c = cosf(w0), al = sinf(w0) / (2.0f * q);
    set(1, -2 * c, 1, 1 + al, -2 * c, 1 - al);
  }

  void lowPass(float fc) {
    float w0 = 2.0f * PI * fc / SAMPLE_RATE, c = cosf(w0), al = sinf(w0) / 1.4142f;
    set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
  }

  void highPass(float fc) {
    float w0 = 2.0f * PI * fc / SAMPLE_RATE, c = cosf(w0), al = sinf(w0) / 1.4142f;
    set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
  }
};

Biquad bassEQ;
Biquad hum[HUM_NOTCHES];
Biquad bassIn, bassOut, trebleIn, trebleOut;   // plot meters
float dcX1 = 0, dcY1 = 0;
float gainDb = 0;

// ---------- Helpers ----------
float readKnobDb() {
  return (analogRead(POT_PIN) / 4095.0f * 2.0f - 1.0f) * MAX_GAIN_DB;
}

float cleanInput(float x) {
  float y = x - dcX1 + 0.995f * dcY1;          // DC blocker
  dcX1 = x; dcY1 = y;
  for (int k = 0; k < HUM_NOTCHES; k++) y = hum[k].process(y);
  return y;
}

void setupI2S(i2s_port_t port, bool isMic) {
  i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(port, I2S_ROLE_MASTER);
  ch.dma_desc_num = 4;
  ch.dma_frame_num = BLOCK_SIZE;
  if (isMic) i2s_new_channel(&ch, NULL, &rxHandle);
  else       i2s_new_channel(&ch, &txHandle, NULL);

  i2s_std_config_t cfg = {
    .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT,
                  isMic ? I2S_SLOT_MODE_MONO : I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED,
      .bclk = isMic ? MIC_BCLK : AMP_BCLK,
      .ws   = isMic ? MIC_WS   : AMP_LRC,
      .dout = isMic ? I2S_GPIO_UNUSED : AMP_DIN,
      .din  = isMic ? MIC_SD   : I2S_GPIO_UNUSED,
      .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
    },
  };
  if (isMic) {
    cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;   // mic L/R pin = GND
    i2s_channel_init_std_mode(rxHandle, &cfg);
    i2s_channel_enable(rxHandle);
  } else {
    i2s_channel_init_std_mode(txHandle, &cfg);
    i2s_channel_enable(txHandle);
  }
}

// ---------- Setup ----------
void setup() {
#if RECORD_MODE
  Serial.setTxBufferSize(8192);
  Serial.begin(921600);
#else
  Serial.begin(115200);
#endif
  analogReadResolution(12);
  analogSetPinAttenuation(POT_PIN, ADC_11db);

  setupI2S(I2S_NUM_0, true);    // mic
  setupI2S(I2S_NUM_1, false);   // amp

  gainDb = readKnobDb();
  bassEQ.lowShelf(BASS_FC, gainDb);
  for (int k = 0; k < HUM_NOTCHES; k++) hum[k].notch(HUM_FREQ * (k + 1), HUM_Q);
  bassIn.lowPass(BASS_FC);      bassOut.lowPass(BASS_FC);
  trebleIn.highPass(TREBLE_FC); trebleOut.highPass(TREBLE_FC);
}

// ---------- Loop (one block = 8 ms) ----------
void loop() {
  // 1. Read a block from the mic
  size_t bytesRead = 0;
  i2s_channel_read(rxHandle, inBuf, sizeof(inBuf), &bytesRead, portMAX_DELAY);
  int n = bytesRead / sizeof(int32_t);
  if (n == 0) return;

  // 2. Update EQ if the knob moved
  float newDb = readKnobDb();
  if (fabsf(newDb - gainDb) > 0.5f) {
    gainDb = newDb;
    bassEQ.lowShelf(BASS_FC, gainDb);
  }

  // 3. Process samples
  static float sBI = 0, sBO = 0, sTI = 0, sTO = 0;
  static int nTotal = 0, blocks = 0;

  for (int i = 0; i < n; i++) {
    float x  = cleanInput((inBuf[i] >> 8) / 8388608.0f);   // 24-bit to float
    float eq = bassEQ.process(x);

    float bI = bassIn.process(x),   bO = bassOut.process(eq);
    float tI = trebleIn.process(x), tO = trebleOut.process(eq);
    sBI += bI * bI; sBO += bO * bO;
    sTI += tI * tI; sTO += tO * tO;

    float y = constrain(eq * VOLUME, -1.0f, 1.0f);
    float r = constrain(x  * VOLUME, -1.0f, 1.0f);

    int32_t out = (int32_t)(y * 2147483520.0f);
    outBuf[2 * i]     = out;
    outBuf[2 * i + 1] = out;

    recBuf[2 * i]     = (int16_t)(r * 32767.0f);
    recBuf[2 * i + 1] = (int16_t)(y * 32767.0f);
  }

  // 4. Send the block to the amp
  size_t bytesWritten = 0;
  i2s_channel_write(txHandle, outBuf, n * 2 * sizeof(int32_t), &bytesWritten, portMAX_DELAY);

#if RECORD_MODE
  // 5a. Send audio to the PC
  const uint8_t sync[2] = {0xA5, 0x5A};
  Serial.write(sync, 2);
  Serial.write((uint8_t *)recBuf, n * 2 * sizeof(int16_t));
#else
  // 5b. Plot bass and treble levels
  nTotal += n;
  if (++blocks >= PLOT_BLOCKS) {
    const float s = 10000.0f;
    Serial.printf("Orig_bass:%.1f,EQ_bass:%.1f,Orig_treble:%.1f,EQ_treble:%.1f\n",
                  sqrtf(sBI / nTotal) * s, sqrtf(sBO / nTotal) * s,
                  sqrtf(sTI / nTotal) * s, sqrtf(sTO / nTotal) * s);
    sBI = sBO = sTI = sTO = 0;
    nTotal = 0; blocks = 0;
  }
#endif
}
