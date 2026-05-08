import numpy as np
import pyqtgraph as pg
from PyQt6.QtCore import QTimer, Qt
from PyQt6.QtGui import QKeySequence, QShortcut
from PyQt6.QtWidgets import (
    QFormLayout,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QSpinBox,
    QSplitter,
    QVBoxLayout,
    QWidget,
)

from .ch346_lib import ChipType, DeviceInfo
from .config import ReceiverConfig
from .ring_buffer import SampleRingBuffer
from .worker import ReceiverWorker, RuntimeStats


class MainWindow(QMainWindow):
    def __init__(self, config: ReceiverConfig) -> None:
        super().__init__()
        self.config = config
        self.ring = SampleRingBuffer(config.adc_channels, config.ring_capacity)
        self.worker = ReceiverWorker(config, self.ring)
        self.refresh_timer = QTimer(self)
        self.refresh_timer.setInterval(config.refresh_ms)
        self.refresh_timer.timeout.connect(self._refresh_plot)

        self._build_ui()
        self._connect_signals()
        self._apply_plot_defaults()

    def _build_ui(self) -> None:
        self.setWindowTitle("CH346 Live Waveform Viewer")
        self.resize(1500, 860)

        central = QWidget(self)
        self.setCentralWidget(central)
        root_layout = QHBoxLayout(central)

        main_splitter = QSplitter(Qt.Orientation.Horizontal, self)
        root_layout.addWidget(main_splitter)
        self.main_splitter = main_splitter

        left_panel = QWidget(self)
        left_panel.setMinimumWidth(320)
        left_panel.setMaximumWidth(420)
        self.left_panel = left_panel
        left_layout = QVBoxLayout(left_panel)

        right_panel = QWidget(self)
        self.right_panel = right_panel
        right_layout = QVBoxLayout(right_panel)

        main_splitter.addWidget(left_panel)
        main_splitter.addWidget(right_panel)
        main_splitter.setStretchFactor(0, 0)
        main_splitter.setStretchFactor(1, 1)

        control_group = QGroupBox("Controls")
        control_layout = QFormLayout(control_group)
        self.device_edit = QLineEdit(self.config.device_path)
        self.display_spin = QSpinBox()
        self.display_spin.setRange(512, 200000)
        self.display_spin.setSingleStep(512)
        self.display_spin.setValue(self.config.display_samples)
        self.refresh_spin = QSpinBox()
        self.refresh_spin.setRange(5, 1000)
        self.refresh_spin.setValue(self.config.refresh_ms)
        self.start_button = QPushButton("Start")
        self.stop_button = QPushButton("Stop")
        self.restart_button = QPushButton("Restart")
        self.fullscreen_button = QPushButton("Hide Controls")
        self.stop_button.setEnabled(False)
        self.restart_button.setEnabled(True)
        button_row = QHBoxLayout()
        button_row.addWidget(self.start_button)
        button_row.addWidget(self.stop_button)
        button_row.addWidget(self.restart_button)
        button_row_2 = QHBoxLayout()
        button_row_2.addWidget(self.fullscreen_button)
        control_layout.addRow("Device", self.device_edit)
        control_layout.addRow("Display samples", self.display_spin)
        control_layout.addRow("Refresh ms", self.refresh_spin)
        control_layout.addRow(button_row)
        control_layout.addRow(button_row_2)
        left_layout.addWidget(control_group)

        info_group = QGroupBox("Device Info")
        info_layout = QFormLayout(info_group)
        self.driver_label = QLabel("-")
        self.chip_label = QLabel("-")
        self.vidpid_label = QLabel("-")
        self.mode_label = QLabel("-")
        self.channel_label = QLabel(str(self.config.adc_channels))
        info_layout.addRow("Driver", self.driver_label)
        info_layout.addRow("Chip", self.chip_label)
        info_layout.addRow("VID/PID", self.vidpid_label)
        info_layout.addRow("Mode", self.mode_label)
        info_layout.addRow("ADC Channels", self.channel_label)
        left_layout.addWidget(info_group)

        stats_group = QGroupBox("Runtime Stats")
        stats_layout = QGridLayout(stats_group)
        self.status_label = QLabel("idle")
        self.rx_bytes_label = QLabel("0")
        self.rx_samples_label = QLabel("0")
        self.mb_per_sec_label = QLabel("0.00")
        self.good_frames_label = QLabel("0")
        self.bad_frames_label = QLabel("0")
        self.crc_label = QLabel("0")
        self.tail_label = QLabel("0")
        self.skipped_label = QLabel("0")
        self.chunks_label = QLabel("0")
        self.invalid_chunks_label = QLabel("0")
        self.overwrites_label = QLabel("0")
        self.available_label = QLabel("0")

        entries = [
            ("State", self.status_label),
            ("RX bytes", self.rx_bytes_label),
            ("RX samples", self.rx_samples_label),
            ("RX MB/s", self.mb_per_sec_label),
            ("Good frames", self.good_frames_label),
            ("Bad frames", self.bad_frames_label),
            ("CRC errors", self.crc_label),
            ("Tail errors", self.tail_label),
            ("Skipped bytes", self.skipped_label),
            ("Chunks", self.chunks_label),
            ("Bad chunk hdr", self.invalid_chunks_label),
            ("Ring overwrites", self.overwrites_label),
            ("Avail bytes", self.available_label),
        ]
        for index, (name, widget) in enumerate(entries):
            row = index // 2
            col = (index % 2) * 2
            stats_layout.addWidget(QLabel(name), row, col)
            stats_layout.addWidget(widget, row, col + 1)
        left_layout.addWidget(stats_group)
        left_layout.addStretch(1)

        colors = [
            (60, 220, 120),
            (255, 180, 60),
            (80, 170, 255),
            (255, 90, 150),
            (190, 120, 255),
            (255, 255, 120),
        ]
        self.plot_widgets = []
        self.curves = []
        right_toolbar = QHBoxLayout()
        right_toolbar.addStretch(1)
        self.right_toggle_button = QPushButton("Hide Controls")
        right_toolbar.addWidget(self.right_toggle_button)
        right_layout.addLayout(right_toolbar)

        plot_splitter = QSplitter(Qt.Orientation.Vertical, self)
        right_layout.addWidget(plot_splitter, 1)
        for idx in range(self.config.adc_channels):
            plot_widget = pg.PlotWidget()
            plot_widget.setMinimumHeight(180)
            plot_widget.plotItem.setTitle(f"CH{idx + 1}")
            curve = plot_widget.plot(pen=pg.mkPen(color=colors[idx % len(colors)], width=1))
            self.plot_widgets.append(plot_widget)
            self.curves.append(curve)
            plot_splitter.addWidget(plot_widget)
        if self.config.adc_channels >= 3:
            plot_splitter.setSizes([280, 280, 280])

    def _apply_plot_defaults(self) -> None:
        pg.setConfigOptions(antialias=False)
        for idx, plot_widget in enumerate(self.plot_widgets):
            plot_widget.setBackground("#111111")
            plot_widget.showGrid(x=True, y=True, alpha=0.25)
            plot_widget.setLabel("left", "Amplitude")
            plot_widget.setLabel("bottom", "Sample Index")
            plot_widget.setClipToView(True)
            plot_widget.setDownsampling(auto=True, mode="peak")
            plot_widget.enableAutoRange(axis="y", enable=False)
            plot_widget.setYRange(0, 4095, padding=0.0)
            if idx != len(self.plot_widgets) - 1:
                plot_widget.setXLink(self.plot_widgets[-1])

    def _connect_signals(self) -> None:
        self.start_button.clicked.connect(self._start_receiver)
        self.stop_button.clicked.connect(self._stop_receiver)
        self.restart_button.clicked.connect(self._restart_receiver)
        self.fullscreen_button.clicked.connect(self._toggle_fullscreen)
        self.right_toggle_button.clicked.connect(self._toggle_fullscreen)
        self.fullscreen_shortcut = QShortcut(QKeySequence("F11"), self)
        self.fullscreen_shortcut.activated.connect(self._toggle_window_fullscreen)
        self.refresh_spin.valueChanged.connect(self.refresh_timer.setInterval)
        self.worker.device_opened.connect(self._on_device_opened)
        self.worker.stats_updated.connect(self._on_stats_updated)
        self.worker.error_occurred.connect(self._on_error)
        self.worker.state_changed.connect(self._on_state_changed)

    def _start_receiver(self) -> None:
        self.config.device_path = self.device_edit.text().strip() or self.config.device_path
        self.config.display_samples = self.display_spin.value()
        self.config.refresh_ms = self.refresh_spin.value()
        self.refresh_timer.setInterval(self.config.refresh_ms)
        self.worker.start()
        self.refresh_timer.start()

    def _stop_receiver(self) -> None:
        self.refresh_timer.stop()
        self.worker.stop()
        self._refresh_plot()

    def _restart_receiver(self) -> None:
        if self.worker.is_running():
            self._stop_receiver()
        self._start_receiver()

    def _chip_name(self, chip_type: int) -> str:
        mapping = {
            ChipType.CH341: "CH341",
            ChipType.CH347T: "CH347T",
            ChipType.CH347F: "CH347F",
            ChipType.CH339W: "CH339W",
            ChipType.CH346C: "CH346C",
        }
        return mapping.get(chip_type, f"Unknown({chip_type})")

    def _on_device_opened(self, info: DeviceInfo) -> None:
        self.driver_label.setText(info.driver_version)
        self.chip_label.setText("Mock Source" if info.chip_type < 0 else self._chip_name(info.chip_type))
        self.vidpid_label.setText("-" if info.chip_type < 0 else f"0x{info.vendor_id:04X} / 0x{info.product_id:04X}")
        self.mode_label.setText("Mock" if info.chip_type < 0 else info.mode_name)
        self.channel_label.setText(str(self.config.adc_channels))

    def _on_stats_updated(self, stats: RuntimeStats) -> None:
        self.rx_bytes_label.setText(str(stats.total_rx_bytes))
        self.rx_samples_label.setText(str(stats.total_rx_samples))
        self.mb_per_sec_label.setText(f"{stats.mb_per_sec:.2f}")
        self.good_frames_label.setText(str(stats.good_frames))
        self.bad_frames_label.setText(str(stats.bad_frames))
        self.crc_label.setText(str(stats.crc_errors))
        self.tail_label.setText(str(stats.tail_errors))
        self.skipped_label.setText(str(stats.skipped_bytes))
        self.chunks_label.setText(str(stats.chunks_emitted))
        self.invalid_chunks_label.setText(str(stats.invalid_chunk_headers))
        self.overwrites_label.setText(str(stats.ring_overwrites))
        self.available_label.setText(str(stats.last_available_bytes))

    def _on_error(self, message: str) -> None:
        self.status_label.setText("error")
        QMessageBox.critical(self, "CH346 Receiver Error", message)

    def _on_state_changed(self, running: bool) -> None:
        self.status_label.setText("running" if running else "stopped")
        self.start_button.setEnabled(not running)
        self.stop_button.setEnabled(running)
        self.restart_button.setEnabled(True)
        if not running:
            self.refresh_timer.stop()

    def _refresh_plot(self) -> None:
        samples = self.ring.latest(self.display_spin.value())
        if samples.size == 0 or samples.shape[1] == 0:
            return
        sample_count = samples.shape[1]
        x = np.arange(sample_count, dtype=np.float32)
        y_all = samples.astype(np.float32, copy=False)
        for idx, curve in enumerate(self.curves):
            curve.setData(x=x, y=y_all[idx])

    def _toggle_fullscreen(self) -> None:
        if self.left_panel.isVisible():
            self.left_panel.hide()
            self.fullscreen_button.setText("Show Controls")
            self.right_toggle_button.setText("Show Controls")
            self.main_splitter.setSizes([0, 1])
        else:
            self._show_controls()

    def _show_controls(self) -> None:
        self.left_panel.show()
        self.fullscreen_button.setText("Hide Controls")
        self.right_toggle_button.setText("Hide Controls")
        self.main_splitter.setSizes([360, 1140])

    def _toggle_window_fullscreen(self) -> None:
        if self.isFullScreen():
            self.showNormal()
        else:
            self.showFullScreen()

    def closeEvent(self, event) -> None:  # noqa: N802
        self._stop_receiver()
        super().closeEvent(event)
