import argparse
import binascii
import struct
from pathlib import Path


MAGIC = b"HC32ADC1"
TAIL_MAGIC = 0x0D0A55AA
FRAME_HEADER_SIZE = 24
FRAME_ALIGNMENT = 512
EXPECTED_PAYLOAD_BYTES = 29688
MAX_CHUNK_LEN = 512


def parse_args():
    parser = argparse.ArgumentParser(description="Analyze raw CH346 capture stream")
    parser.add_argument("--input", required=True, help="Path to capture_raw.bin")
    parser.add_argument("--frame-alignment", type=int, default=FRAME_ALIGNMENT)
    parser.add_argument("--expected-payload-bytes", type=int, default=EXPECTED_PAYLOAD_BYTES)
    parser.add_argument("--ch346-dechunk", action="store_true", help="Decode [4B len][chunk] stream first")
    parser.add_argument("--max-events", type=int, default=50, help="Max gaps/errors to print")
    return parser.parse_args()


def align_up(value, alignment):
    if alignment == 0:
        return value
    return ((value + alignment - 1) // alignment) * alignment


def dechunk_stream(raw):
    out = bytearray()
    offset = 0
    chunks = 0

    while offset + 4 <= len(raw):
        chunk_len = struct.unpack_from("<I", raw, offset)[0]
        offset += 4
        if chunk_len == 0 or chunk_len > MAX_CHUNK_LEN:
            raise ValueError(f"invalid chunk length {chunk_len} at offset {offset - 4}")
        if offset + chunk_len > len(raw):
            raise ValueError(f"truncated chunk at offset {offset - 4}, len={chunk_len}")
        out.extend(raw[offset:offset + chunk_len])
        offset += chunk_len
        chunks += 1

    trailing = len(raw) - offset
    return bytes(out), chunks, trailing


def parse_header(buf, offset):
    magic = buf[offset:offset + 8]
    frame_no, payload_bytes, payload_crc32, flags = struct.unpack_from("<IIII", buf, offset + 8)
    return magic, frame_no, payload_bytes, payload_crc32, flags


def analyze_stream(buf, expected_payload_bytes, frame_alignment, max_events):
    offset = 0
    good_frames = 0
    bad_frames = 0
    crc_errors = 0
    tail_errors = 0
    skipped_bytes = 0
    sync_losses = 0
    missing_frames = 0
    rollback_events = 0
    last_frame_no = None
    gap_events = []
    rollback_log = []
    error_log = []

    while len(buf) - offset >= FRAME_HEADER_SIZE:
        magic, frame_no, payload_bytes, payload_crc32, flags = parse_header(buf, offset)

        if magic != MAGIC or payload_bytes == 0 or payload_bytes % 2 != 0 or payload_bytes != expected_payload_bytes:
            offset += 1
            skipped_bytes += 1
            continue

        raw_frame_size = FRAME_HEADER_SIZE + payload_bytes + 4
        total_frame_size = align_up(raw_frame_size, frame_alignment)
        if len(buf) - offset < total_frame_size:
            break

        payload_start = offset + FRAME_HEADER_SIZE
        payload_end = payload_start + payload_bytes
        payload = buf[payload_start:payload_end]
        computed_crc = binascii.crc32(payload) & 0xFFFFFFFF
        if computed_crc != payload_crc32:
            if len(error_log) < max_events:
                error_log.append(
                    f"crc error at offset={offset} frame_no={frame_no} hdr_crc=0x{payload_crc32:08X} calc_crc=0x{computed_crc:08X} flags=0x{flags:08X}"
                )
            offset += 1
            bad_frames += 1
            crc_errors += 1
            continue

        tail_magic = struct.unpack_from("<I", buf, payload_end)[0]
        if tail_magic != TAIL_MAGIC:
            if len(error_log) < max_events:
                error_log.append(
                    f"tail error at offset={offset} frame_no={frame_no} tail=0x{tail_magic:08X}"
                )
            offset += 1
            bad_frames += 1
            tail_errors += 1
            continue

        if skipped_bytes > 0:
            sync_losses += 1

        if last_frame_no is not None:
            expected = (last_frame_no + 1) & 0xFFFFFFFF
            if frame_no != expected:
                if frame_no > expected:
                    gap = frame_no - expected
                    missing_frames += gap
                    if len(gap_events) < max_events:
                        gap_events.append(
                            f"gap prev={last_frame_no} current={frame_no} missing={gap}"
                        )
                else:
                    rollback_events += 1
                    if len(rollback_log) < max_events:
                        rollback_log.append(
                            f"rollback prev={last_frame_no} current={frame_no}"
                        )

        last_frame_no = frame_no
        good_frames += 1
        offset += total_frame_size
        skipped_bytes = 0

    return {
        "good_frames": good_frames,
        "bad_frames": bad_frames,
        "crc_errors": crc_errors,
        "tail_errors": tail_errors,
        "sync_losses": sync_losses,
        "missing_frames": missing_frames,
        "rollback_events": rollback_events,
        "remaining_bytes": len(buf) - offset,
        "last_frame_no": last_frame_no,
        "gap_events": gap_events,
        "rollback_log": rollback_log,
        "error_log": error_log,
    }


def main():
    args = parse_args()
    raw = Path(args.input).read_bytes()

    chunks = None
    trailing = None
    if args.ch346_dechunk:
        raw, chunks, trailing = dechunk_stream(raw)

    stats = analyze_stream(raw, args.expected_payload_bytes, args.frame_alignment, args.max_events)

    print(f"input_bytes={len(Path(args.input).read_bytes())}")
    if args.ch346_dechunk:
        print(f"dechunked_bytes={len(raw)} chunks={chunks} trailing_bytes={trailing}")
    print(
        "good_frames={good_frames} bad_frames={bad_frames} crc_errors={crc_errors} tail_errors={tail_errors} "
        "sync_losses={sync_losses} missing_frames={missing_frames} rollback_events={rollback_events} "
        "remaining_bytes={remaining_bytes} last_frame_no={last_frame_no}".format(**stats)
    )

    if stats["error_log"]:
        print("error_samples:")
        for line in stats["error_log"]:
            print(f"  {line}")

    if stats["gap_events"]:
        print("gap_samples:")
        for line in stats["gap_events"]:
            print(f"  {line}")

    if stats["rollback_log"]:
        print("rollback_samples:")
        for line in stats["rollback_log"]:
            print(f"  {line}")


if __name__ == "__main__":
    main()
