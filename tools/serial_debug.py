import serial
import serial.tools.list_ports as list_ports
import numpy as np
from scipy.io import wavfile
import time
import datetime
import threading


# === Configuration ===
BAUDRATE = 500000
# === End of configuration ===


# Scans available ports and returns the one to use (possibly querying the user)
def get_port_to_use() -> str:
    ports = list(list_ports.comports())
    if not ports:
        print("No serial ports found.")
        exit(1)

    print("Available serial ports:")
    for i, port in enumerate(ports):
        print(port)
        print(f"  [{i}] {port.device} - {port.description}")

    if len(ports) == 1:
        selection = 0
    else:
        selection = input("Select port number: ")
        try:
            selection = int(selection)
            if selection < 0 or selection >= len(ports):
                raise ValueError
        except ValueError:
            print("Invalid selection.")
            exit(1)

    return ports[selection].device


# Decodes two bytes in format:
# char 0: 0 0 1 n9 n8 n7 n6 n5 (range is 32-63)
# char 1: 0 1 b n4 n3 n2 n1 n0 (range is 64-127)
# nx is bit x of the sample, b is the button value
def decode_sample(buf: bytes) -> tuple[int | None, bool | None]:
    if type(buf) != bytes or len(buf) != 2 \
            or buf[0] < 32 or buf[0] > 63 \
            or buf[1] < 64 or buf[1] > 127:
        return None, None
    
    unsigned = (buf[0] & 0b00011111) << 5 | (buf[1] & 0b00011111)
    signed = -(unsigned & 0x200) + (unsigned & 0x1FF)
    buttonVal = bool(buf[1] & 0b00100000)
    return signed, buttonVal


def read_data(ser: serial.Serial) -> tuple[list, list, float]:
    stopEvent = threading.Event()
    def wait_for_enter():
        input()
        stopEvent.set()
    
    waitForEnterThread = threading.Thread(target=wait_for_enter, daemon=True)
    waitForEnterThread.start()

    print("Reading data. Press ENTER to quit.")

    byteBuffer = b""
    samples = []
    buttonSamples = []
    tStart = 0
    tLastPrint = 0
    sampleLastPrint = 0

    ser.reset_input_buffer()
    ser.reset_output_buffer()
    while not stopEvent.is_set():
        byteBuffer = byteBuffer + ser.read(2-len(byteBuffer))
        if len(byteBuffer) < 2:
            print("Waiting for data...")
            continue

        num, buttonVal = decode_sample(byteBuffer)
        if num == None:
            # Misaligned bytes - purge one byte and read again 
            print("Skipping bad/misaligned byte")
            byteBuffer = byteBuffer[1:]
            continue
        else:
            # Successful read - purge buffer
            byteBuffer = b""
        
        t = time.time()
        if len(samples) == 0:
            tStart = t
        samples.append(num)
        buttonSamples.append(buttonVal)

        if t - tLastPrint > 0.2 and len(samples) - sampleLastPrint >= 3:
            tLastPrint = t
            window = np.array(samples[sampleLastPrint:])
            sampleLastPrint = len(samples)
            filtered =  np.min([window[2:], window[1:-1], window[:-2]], axis=0)
            peak = np.max(filtered)
            print(f"btn {buttonVal:1} | {t - tStart:.2f} s | {len(samples)} samples | peak {peak:3}")

    print("Done reading data.")
    fs = len(samples) / (time.time() - tStart)
    return (samples, buttonSamples, fs)


portName = get_port_to_use()
print(f"Connecting to {portName} at {BAUDRATE} baud...")

try:
    with serial.Serial(portName, BAUDRATE, timeout=1) as ser:
        print(f"Connected to {portName}.")
        samples, buttonSamples, fs = read_data(ser)
except serial.SerialException as e:
    print(f"Error: {e}")
    exit(1)

s = np.std(samples)
m = np.mean(samples)
print(f"Read {len(samples)/fs:.2f} s ({len(samples)} samples @ {fs:.2f} Hz), mean {m:.2f}, std {s:.2f}")

ts = datetime.datetime.now().strftime("%Y-%m-%d_%H-%M-%S")
fname = f"data_{ts}.wav"
audioData = np.array([samples, buttonSamples], dtype=np.int16).transpose()
wavfile.write(fname, int(fs), audioData)
print(f"Data written to {fname}")
