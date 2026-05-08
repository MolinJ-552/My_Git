# CH346 PyQt Receiver

This is a standalone Python project for RK3588 that receives data from a CH346 device through the Linux vendor library and displays a high-refresh waveform with PyQt6 and `pyqtgraph`.

It does not modify the original C project. The implementation follows the same device bring-up sequence used by the existing C code:

1. `CH346OpenDevice`
2. `CH34x_GetDriverVersion`
3. `CH34x_GetChipType`
4. `CH34X_GetDeviceID`
5. `CH346_GetMode`
6. `CH346_SlaveInit`
7. `CH34xSetTimeout`
8. `CH346_Slave_FIFOReset`
9. `CH346_Slave_Control(true)`
10. Repeated `CH346_Slave_QueryData` + `CH346_Slave_ReadData`

## Features

- Direct CH346 Linux library access with `ctypes`
- High-refresh waveform rendering with `PyQt6` + `pyqtgraph`
- Background acquisition thread
- Shared ring buffer to reduce UI update overhead
- 3-channel interleaved ADC waveform display (`CH1/CH2/CH3`)
- Two decode modes:
  - `raw-int16`: treat incoming stream as little-endian `int16`
  - `framed-hc32`: decode optional CH346 chunks and `HC32ADC1` frames like the current C pipeline
- Real-time status:
  - RX bytes
  - RX samples
  - RX MB/s
  - good/bad frames
  - skipped bytes
  - ring overwrites

## RK3588 setup

Install dependencies:

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
```

If the vendor library is not in a default linker path, set one of these:

```bash
export LD_LIBRARY_PATH=/path/to/CH341PAR_LINUX/lib/aarch64/dynamic:$LD_LIBRARY_PATH
export CH346_LIB_PATH=/path/to/CH341PAR_LINUX/lib/aarch64/dynamic/libch347.so
```

## Run

Windows or desktop UI smoke test without hardware:

```bash
python app.py --input-source mock-sine
```

Raw `int16` mode:

```bash
python3 app.py --input-source ch346 --device /dev/ch34x_pis0 --decode-mode raw-int16
```

Framed HC32 mode:

```bash
python3 app.py \
  --input-source ch346 \
  --device /dev/ch34x_pis0 \
  --decode-mode framed-hc32 \
  --ch346-dechunk \
  --adc-channels 3 \
  --expected-payload-bytes 29688
```

If you want a larger visible waveform window:

```bash
python3 app.py --display-samples 8192 --refresh-ms 16
```

## Notes

- The library filename used by the vendor package is `libch347.so`, even for CH346 APIs.
- On RK3588, use the `aarch64/dynamic` library package from the vendor Linux SDK.
- The first implementation focuses on receiving and displaying live data. Downstream feature extraction and model inference can be added later on top of the same acquisition path.
- On Windows, `mock-sine` lets you test the UI and plot refresh path before moving to RK3588 hardware.
- Based on the current HC32 ADC configuration, incoming payload samples are treated as 3-channel interleaved data: `CH1, CH2, CH3, CH1, CH2, CH3, ...`.
