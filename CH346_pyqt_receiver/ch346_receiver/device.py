from dataclasses import dataclass
from typing import Optional

from .ch346_lib import CH346Library, DeviceInfo
from .config import ReceiverConfig


@dataclass
class OpenedDevice:
    fd: int
    info: DeviceInfo


class CH346Device:
    def __init__(self, config: ReceiverConfig) -> None:
        self.config = config
        self.library = CH346Library(config.lib_path)
        self.fd: Optional[int] = None
        self.info: Optional[DeviceInfo] = None
        self.enabled = False

    def open(self) -> OpenedDevice:
        self.fd = self.library.open_device(self.config.device_path)
        self.info = self.library.read_device_info(self.fd)
        self.library.slave_init(self.fd)
        if "ch34x_pis" in self.config.device_path:
            self.library.set_timeout(self.fd, self.config.write_timeout_ms, self.config.read_timeout_ms)
        self.library.slave_fifo_reset(self.fd)
        self.library.slave_control(self.fd, True)
        self.enabled = True
        return OpenedDevice(fd=self.fd, info=self.info)

    def query_available(self) -> int:
        if self.fd is None:
            return 0
        return self.library.slave_query_data(self.fd)

    def read(self, length: int) -> bytes:
        if self.fd is None:
            return b""
        return self.library.slave_read_data(self.fd, length)

    def stop(self) -> None:
        if self.fd is None:
            return
        if self.enabled:
            try:
                self.library.slave_control(self.fd, False)
            except Exception:
                pass
            self.enabled = False
        self.library.close_device(self.fd)
        self.fd = None
