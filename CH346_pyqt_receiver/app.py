import argparse
import sys

from PyQt6.QtWidgets import QApplication

from ch346_receiver.config import ReceiverConfig
from ch346_receiver.main_window import MainWindow


def parse_args() -> ReceiverConfig:
    parser = argparse.ArgumentParser(description="CH346 live receiver and waveform viewer")
    parser.add_argument(
        "--input-source",
        choices=["ch346", "mock-sine"],
        default="ch346",
        help="Use live CH346 input or a built-in mock waveform source",
    )
    parser.add_argument("--device", default="/dev/ch34x_pis0", help="CH346 device node")
    parser.add_argument("--lib-path", default=None, help="Path to libch347.so")
    parser.add_argument(
        "--decode-mode",
        choices=["raw-int16", "framed-hc32"],
        default="raw-int16",
        help="Decode incoming bytes directly or using the HC32 framed protocol",
    )
    parser.add_argument("--ch346-dechunk", action="store_true", help="Decode [4B len][chunk] stream first")
    parser.add_argument("--query-threshold", type=int, default=4096, help="Minimum available bytes before reading")
    parser.add_argument("--read-size", type=int, default=32768, help="Bytes to request per read")
    parser.add_argument("--sample-rate", type=int, default=200000, help="Displayed sample rate metadata")
    parser.add_argument("--adc-channels", type=int, default=3, help="Interleaved ADC channel count")
    parser.add_argument("--display-samples", type=int, default=4096, help="Number of recent samples to draw")
    parser.add_argument("--ring-capacity", type=int, default=524288, help="Ring buffer capacity in samples")
    parser.add_argument("--refresh-ms", type=int, default=16, help="Waveform refresh interval")
    parser.add_argument("--read-timeout-ms", type=int, default=2000)
    parser.add_argument("--write-timeout-ms", type=int, default=2000)
    parser.add_argument("--expected-payload-bytes", type=int, default=29688)
    parser.add_argument("--frame-alignment", type=int, default=512)
    parser.add_argument("--frame-magic", default="HC32ADC1")
    parser.add_argument("--frame-tail-magic", type=lambda value: int(value, 0), default=0x0D0A55AA)
    args = parser.parse_args()
    return ReceiverConfig(
        input_source=args.input_source,
        device_path=args.device,
        lib_path=args.lib_path,
        decode_mode=args.decode_mode,
        ch346_dechunk=args.ch346_dechunk,
        query_threshold=args.query_threshold,
        read_size=args.read_size,
        sample_rate=args.sample_rate,
        adc_channels=args.adc_channels,
        display_samples=args.display_samples,
        ring_capacity=args.ring_capacity,
        refresh_ms=args.refresh_ms,
        read_timeout_ms=args.read_timeout_ms,
        write_timeout_ms=args.write_timeout_ms,
        expected_payload_bytes=args.expected_payload_bytes,
        frame_alignment=args.frame_alignment,
        frame_magic=args.frame_magic.encode("ascii"),
        frame_tail_magic=args.frame_tail_magic,
    )


def main() -> int:
    config = parse_args()
    app = QApplication(sys.argv)
    window = MainWindow(config)
    window.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
