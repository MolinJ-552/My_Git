import threading
import time
from dataclasses import dataclass
from typing import Optional

import numpy as np
from PyQt6.QtCore import QObject, pyqtSignal

from .ch346_lib import CH346Error, DeviceInfo
from .config import ReceiverConfig
from .decoder import StreamDecoder
from .device import CH346Device
from .ring_buffer import SampleRingBuffer


@dataclass
class RuntimeStats:
    total_rx_bytes: int = 0
    total_rx_samples: int = 0
    mb_per_sec: float = 0.0
    good_frames: int = 0
    bad_frames: int = 0
    crc_errors: int = 0
    tail_errors: int = 0
    skipped_bytes: int = 0
    chunks_emitted: int = 0
    invalid_chunk_headers: int = 0
    ring_overwrites: int = 0
    last_available_bytes: int = 0


class ReceiverWorker(QObject):
    device_opened = pyqtSignal(object)
    stats_updated = pyqtSignal(object)
    error_occurred = pyqtSignal(str)
    state_changed = pyqtSignal(bool)

    def __init__(self, config: ReceiverConfig, ring: SampleRingBuffer) -> None:
        super().__init__()
        self.config = config
        self.ring = ring
        self._stop_event = threading.Event()
        self._thread: Optional[threading.Thread] = None
        self._device: Optional[CH346Device] = None
        self._decoder = StreamDecoder(config)
        self._demux_leftover = np.empty(0, dtype=np.int16)
        self._running = False

    def start(self) -> None:
        if self._thread is not None and self._thread.is_alive():
            return
        self._decoder = StreamDecoder(self.config)
        self._demux_leftover = np.empty(0, dtype=np.int16)
        self.ring.clear()
        self._stop_event.clear()
        self._thread = threading.Thread(target=self._run, name="ch346-rx", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop_event.set()
        if self._device is not None:
            self._device.stop()
        if self._thread is not None:
            self._thread.join(timeout=2.0)
            self._thread = None

    def is_running(self) -> bool:
        return self._running

    def _emit_stats(self, stats: RuntimeStats) -> None:
        _written, overwrites = self.ring.snapshot_counters()
        stats.ring_overwrites = overwrites
        decoder_stats = self._decoder.stats
        stats.good_frames = decoder_stats.good_frames
        stats.bad_frames = decoder_stats.bad_frames
        stats.crc_errors = decoder_stats.crc_errors
        stats.tail_errors = decoder_stats.tail_errors
        stats.skipped_bytes = decoder_stats.skipped_bytes
        stats.chunks_emitted = decoder_stats.chunks_emitted
        stats.invalid_chunk_headers = decoder_stats.invalid_chunk_headers
        self.stats_updated.emit(stats)

    def _run(self) -> None:
        stats = RuntimeStats()
        bytes_since_last = 0
        t_last = time.perf_counter()
        t_stats = t_last

        try:
            if self.config.input_source == "mock-sine":
                self._run_mock_source(stats)
                return

            self._device = CH346Device(self.config)
            opened = self._device.open()
            self._running = True
            self.device_opened.emit(opened.info)
            self.state_changed.emit(True)

            while not self._stop_event.is_set():
                available = self._device.query_available()
                stats.last_available_bytes = available
                if available < self.config.query_threshold:
                    time.sleep(0.001)
                    now = time.perf_counter()
                    if now - t_stats >= 0.25:
                        self._emit_stats(stats)
                        t_stats = now
                    continue

                read_size = min(self.config.read_size, available)
                payload = self._device.read(read_size)
                if not payload:
                    time.sleep(0.001)
                    continue

                stats.total_rx_bytes += len(payload)
                bytes_since_last += len(payload)
                decoded = self._decoder.feed(payload)
                if decoded.size:
                    channel_samples = self._demux_channels(decoded)
                    if channel_samples.shape[1] > 0:
                        self.ring.extend(channel_samples)
                        stats.total_rx_samples += int(channel_samples.shape[1])

                now = time.perf_counter()
                dt = now - t_last
                if dt >= 0.25:
                    stats.mb_per_sec = (bytes_since_last / (1024.0 * 1024.0)) / dt
                    t_last = now
                    bytes_since_last = 0
                if now - t_stats >= 0.1:
                    self._emit_stats(stats)
                    t_stats = now

        except CH346Error as exc:
            self.error_occurred.emit(str(exc))
        except Exception as exc:  # pragma: no cover
            self.error_occurred.emit(f"Unexpected receiver error: {exc}")
        finally:
            self._running = False
            if self._device is not None:
                self._device.stop()
                self._device = None
            self.state_changed.emit(False)

    def _run_mock_source(self, stats: RuntimeStats) -> None:
        self._running = True
        self.state_changed.emit(True)
        self.device_opened.emit(
            DeviceInfo(
                driver_version="mock",
                chip_type=-1,
                vendor_id=0,
                product_id=0,
                mode=0,
            )
        )

        phase = 0.0
        chunk_samples = 2048
        f1 = 120.0
        f2 = 1370.0
        noise_scale = 180.0
        amplitude = 12000.0
        t_last = time.perf_counter()
        t_stats = t_last
        bytes_since_last = 0

        while not self._stop_event.is_set():
            start = phase
            phase += chunk_samples
            sample_index = np.arange(start, start + chunk_samples, dtype=np.float64)
            t = sample_index / float(max(self.config.sample_rate, 1))
            channel_data = []
            for idx in range(self.config.adc_channels):
                signal = (
                    (0.65 - idx * 0.08) * np.sin(2.0 * np.pi * (f1 + idx * 35.0) * t)
                    + (0.20 + idx * 0.02) * np.sin(2.0 * np.pi * (f2 + idx * 120.0) * t)
                    + noise_scale / amplitude * np.random.randn(chunk_samples)
                )
                channel_data.append(np.clip(signal * amplitude, -32768, 32767).astype(np.int16))
            decoded = np.vstack(channel_data)
            self.ring.extend(decoded)

            payload_bytes = int(decoded.shape[1] * decoded.shape[0] * 2)
            stats.total_rx_bytes += payload_bytes
            stats.total_rx_samples += int(decoded.shape[1])
            stats.last_available_bytes = payload_bytes
            bytes_since_last += payload_bytes

            now = time.perf_counter()
            dt = now - t_last
            if dt >= 0.25:
                stats.mb_per_sec = (bytes_since_last / (1024.0 * 1024.0)) / dt
                t_last = now
                bytes_since_last = 0
            if now - t_stats >= 0.1:
                self._emit_stats(stats)
                t_stats = now

            sleep_s = chunk_samples / float(max(self.config.sample_rate, 1))
            time.sleep(min(max(sleep_s, 0.001), 0.02))

    def _demux_channels(self, samples: np.ndarray) -> np.ndarray:
        channel_count = max(self.config.adc_channels, 1)
        if channel_count == 1:
            return samples.reshape(1, -1)

        if self._demux_leftover.size:
            samples = np.concatenate((self._demux_leftover, samples))

        usable = (samples.size // channel_count) * channel_count
        if usable == 0:
            self._demux_leftover = samples.copy()
            return np.empty((channel_count, 0), dtype=np.int16)

        self._demux_leftover = samples[usable:].copy()
        grouped = samples[:usable].reshape(-1, channel_count)
        return grouped.T.copy()
