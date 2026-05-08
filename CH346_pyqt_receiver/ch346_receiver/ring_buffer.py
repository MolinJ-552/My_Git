import threading
from typing import Tuple

import numpy as np


class SampleRingBuffer:
    def __init__(self, channel_count: int, capacity: int) -> None:
        self.channel_count = channel_count
        self.capacity = capacity
        self.data = np.zeros((channel_count, capacity), dtype=np.int16)
        self.total_written = 0
        self.overwrites = 0
        self._lock = threading.Lock()

    def extend(self, samples: np.ndarray) -> None:
        if samples.size == 0:
            return
        if samples.ndim != 2 or samples.shape[0] != self.channel_count:
            raise ValueError("samples must be shaped as [channel_count, sample_count]")
        sample_count = int(samples.shape[1])
        if sample_count == 0:
            return
        with self._lock:
            if sample_count >= self.capacity:
                self.data[:, :] = samples[:, -self.capacity :]
                self.total_written += sample_count
                self.overwrites += sample_count - self.capacity
                return

            start = self.total_written % self.capacity
            first = min(self.capacity - start, sample_count)
            self.data[:, start : start + first] = samples[:, :first]
            remain = sample_count - first
            if remain:
                self.data[:, :remain] = samples[:, first:]

            oldest_before = max(self.total_written - self.capacity, 0)
            self.total_written += sample_count
            oldest_after = max(self.total_written - self.capacity, 0)
            if oldest_after > oldest_before:
                self.overwrites += oldest_after - oldest_before

    def latest(self, count: int) -> np.ndarray:
        with self._lock:
            available = min(self.total_written, self.capacity)
            if available == 0:
                return np.empty((self.channel_count, 0), dtype=np.int16)
            count = min(count, available)
            end = self.total_written % self.capacity
            start = (self.total_written - count) % self.capacity
            if start < end:
                return self.data[:, start:end].copy()
            return np.concatenate((self.data[:, start:], self.data[:, :end]), axis=1).copy()

    def snapshot_counters(self) -> Tuple[int, int]:
        with self._lock:
            return self.total_written, self.overwrites

    def clear(self) -> None:
        with self._lock:
            self.data.fill(0)
            self.total_written = 0
            self.overwrites = 0
