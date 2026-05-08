import binascii
import struct
from dataclasses import dataclass
from typing import List

import numpy as np

from .config import ReceiverConfig


@dataclass
class DecoderStats:
    good_frames: int = 0
    bad_frames: int = 0
    crc_errors: int = 0
    tail_errors: int = 0
    skipped_bytes: int = 0
    chunks_emitted: int = 0
    invalid_chunk_headers: int = 0


class RawInt16Decoder:
    def __init__(self) -> None:
        self._leftover = b""

    def feed(self, data: bytes) -> np.ndarray:
        if not data:
            return np.empty(0, dtype=np.int16)
        payload = self._leftover + data
        usable = (len(payload) // 2) * 2
        self._leftover = payload[usable:]
        if usable == 0:
            return np.empty(0, dtype=np.int16)
        return np.frombuffer(payload[:usable], dtype="<i2").copy()


class CH346ChunkParser:
    MAX_CHUNK_LEN = 512

    def __init__(self, stats: DecoderStats) -> None:
        self.stats = stats
        self.header = bytearray()
        self.reading_chunk = False
        self.chunk_length = 0
        self.chunk_bytes_read = 0

    def feed(self, data: bytes) -> bytes:
        output = bytearray()
        offset = 0
        while offset < len(data):
            if not self.reading_chunk:
                need = 4 - len(self.header)
                take = min(need, len(data) - offset)
                self.header.extend(data[offset : offset + take])
                offset += take
                if len(self.header) < 4:
                    break
                self.chunk_length = struct.unpack("<I", self.header)[0]
                self.header.clear()
                self.chunk_bytes_read = 0
                if self.chunk_length == 0 or self.chunk_length > self.MAX_CHUNK_LEN:
                    self.stats.invalid_chunk_headers += 1
                    self.reading_chunk = False
                    continue
                self.reading_chunk = True

            remaining = self.chunk_length - self.chunk_bytes_read
            take = min(remaining, len(data) - offset)
            output.extend(data[offset : offset + take])
            offset += take
            self.chunk_bytes_read += take
            if self.chunk_bytes_read == self.chunk_length:
                self.reading_chunk = False
                self.stats.chunks_emitted += 1
        return bytes(output)


class HC32FrameDecoder:
    HEADER_SIZE = 24

    def __init__(self, config: ReceiverConfig, stats: DecoderStats) -> None:
        self.config = config
        self.stats = stats
        self.buffer = bytearray()

    def _align_up(self, value: int) -> int:
        alignment = self.config.frame_alignment
        if alignment == 0:
            return value
        return ((value + alignment - 1) // alignment) * alignment

    def feed(self, data: bytes) -> np.ndarray:
        if data:
            self.buffer.extend(data)
        decoded: List[np.ndarray] = []
        offset = 0

        while len(self.buffer) - offset >= self.HEADER_SIZE:
            magic = bytes(self.buffer[offset : offset + 8])
            if magic != self.config.frame_magic:
                self.stats.skipped_bytes += 1
                offset += 1
                continue

            frame_no, payload_bytes, payload_crc32, _flags = struct.unpack_from("<IIII", self.buffer, offset + 8)
            if payload_bytes == 0 or payload_bytes % 2 != 0:
                self.stats.bad_frames += 1
                offset += 1
                continue
            if self.config.expected_payload_bytes and payload_bytes != self.config.expected_payload_bytes:
                self.stats.bad_frames += 1
                offset += 1
                continue

            raw_frame_size = self.HEADER_SIZE + payload_bytes + 4
            total_frame_size = self._align_up(raw_frame_size)
            if len(self.buffer) - offset < total_frame_size:
                break

            payload_start = offset + self.HEADER_SIZE
            payload_end = payload_start + payload_bytes
            payload = bytes(self.buffer[payload_start:payload_end])
            computed_crc = binascii.crc32(payload) & 0xFFFFFFFF
            if computed_crc != payload_crc32:
                self.stats.bad_frames += 1
                self.stats.crc_errors += 1
                offset += 1
                continue

            tail_magic = struct.unpack_from("<I", self.buffer, payload_end)[0]
            if tail_magic != self.config.frame_tail_magic:
                self.stats.bad_frames += 1
                self.stats.tail_errors += 1
                offset += 1
                continue

            decoded.append(np.frombuffer(payload, dtype="<i2").copy())
            self.stats.good_frames += 1
            offset += total_frame_size

        if offset:
            del self.buffer[:offset]

        if not decoded:
            return np.empty(0, dtype=np.int16)
        return np.concatenate(decoded)


class StreamDecoder:
    def __init__(self, config: ReceiverConfig) -> None:
        self.stats = DecoderStats()
        self.raw_decoder = RawInt16Decoder()
        self.chunk_parser = CH346ChunkParser(self.stats) if config.ch346_dechunk else None
        self.frame_decoder = HC32FrameDecoder(config, self.stats) if config.decode_mode == "framed-hc32" else None

    def feed(self, data: bytes) -> np.ndarray:
        payload = data
        if self.chunk_parser is not None:
            payload = self.chunk_parser.feed(payload)
        if self.frame_decoder is not None:
            return self.frame_decoder.feed(payload)
        return self.raw_decoder.feed(payload)
