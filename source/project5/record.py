"""
ELIC 329 - Project 5: record the ESP32 bass EQ to WAV files

1. In bass_eq.ino set  #define RECORD_MODE 1  and upload.
2. CLOSE the Arduino Serial Monitor / Plotter (only one program can use the port).
3. Run:   python record.py COM3 20
          (port, seconds). Turn the knob while it records.
4. Output files (play them in any media player):
     original.wav   - mic signal before the EQ
     equalized.wav  - after the bass EQ
     compare.wav    - stereo: left = original, right = equalized

Needs pyserial:  pip install pyserial
"""
import sys, time, wave, struct
import serial

PORT    = sys.argv[1] if len(sys.argv) > 1 else "COM3"
SECONDS = float(sys.argv[2]) if len(sys.argv) > 2 else 20
FS      = 16000
BLOCK   = 128                     # samples per block (must match BLOCK_SIZE)
PAYLOAD = BLOCK * 2 * 2           # 128 x (orig + EQ) x 2 bytes = 512 bytes
SYNC    = b"\xA5\x5A"

ser = serial.Serial(PORT, 921600, timeout=1)
time.sleep(2)                     # ESP32 resets when the port opens
ser.reset_input_buffer()

need = int(SECONDS * FS)          # samples per channel to record
orig, eq = [], []
buf = bytearray()
print(f"Recording {SECONDS:.0f} s from {PORT} ... turn the knob now")

while len(orig) < need:
    buf += ser.read(4096)
    while True:
        k = buf.find(SYNC)
        if k < 0 or len(buf) < k + 2 + PAYLOAD:
            break                 # wait for a full block
        block = buf[k + 2 : k + 2 + PAYLOAD]
        del buf[: k + 2 + PAYLOAD]
        vals = struct.unpack(f"<{BLOCK * 2}h", block)
        orig.extend(vals[0::2])
        eq.extend(vals[1::2])
    print(f"\r  {len(orig) / FS:5.1f} s", end="")

ser.close()
orig, eq = orig[:need], eq[:need]
print("\nSaving ...")

def save(name, channels):
    with wave.open(name, "wb") as w:
        w.setnchannels(len(channels))
        w.setsampwidth(2)          # 16-bit
        w.setframerate(FS)
        frames = bytearray()
        for samples in zip(*channels):
            frames += struct.pack(f"<{len(samples)}h", *samples)
        w.writeframes(bytes(frames))
    print("  saved", name)

save("original.wav",  [orig])
save("equalized.wav", [eq])
save("compare.wav",   [orig, eq])
print("Done.")
