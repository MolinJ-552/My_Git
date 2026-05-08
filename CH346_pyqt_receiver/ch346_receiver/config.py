from dataclasses import dataclass
from typing import Optional


@dataclass
class ReceiverConfig:
    input_source: str
    device_path: str
    lib_path: Optional[str]
    decode_mode: str
    ch346_dechunk: bool
    query_threshold: int
    read_size: int
    sample_rate: int
    adc_channels: int
    display_samples: int
    ring_capacity: int
    refresh_ms: int
    read_timeout_ms: int
    write_timeout_ms: int
    expected_payload_bytes: int
    frame_alignment: int
    frame_magic: bytes
    frame_tail_magic: int
