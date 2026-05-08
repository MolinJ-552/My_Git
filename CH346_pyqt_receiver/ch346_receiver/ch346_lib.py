import ctypes
import os
from dataclasses import dataclass
from typing import Optional, Tuple


class CH346Error(RuntimeError):
    pass


class ChipType:
    CH341 = 0
    CH347T = 1
    CH347F = 2
    CH339W = 3
    CH346C = 4


@dataclass
class DeviceInfo:
    driver_version: str
    chip_type: int
    vendor_id: int
    product_id: int
    mode: int

    @property
    def mode_name(self) -> str:
        return "FIFO" if self.mode == 0 else "SPI"


class CH346Library:
    def __init__(self, lib_path: Optional[str] = None) -> None:
        self.lib_path = lib_path or self._resolve_library_path()
        self.lib = ctypes.CDLL(self.lib_path)
        self._bind()

    def _resolve_library_path(self) -> str:
        candidates = []
        env_path = os.environ.get("CH346_LIB_PATH")
        if env_path:
            candidates.append(env_path)
        candidates.extend(
            [
                "libch347.so",
                "/usr/lib/libch347.so",
                "/usr/local/lib/libch347.so",
                "/opt/libch347.so",
            ]
        )
        for candidate in candidates:
            if os.path.isabs(candidate):
                if os.path.exists(candidate):
                    return candidate
            else:
                return candidate
        raise CH346Error("Could not resolve libch347.so. Set CH346_LIB_PATH or pass --lib-path.")

    def _bind(self) -> None:
        self.lib.CH346OpenDevice.argtypes = [ctypes.c_char_p]
        self.lib.CH346OpenDevice.restype = ctypes.c_int

        self.lib.CH346CloseDevice.argtypes = [ctypes.c_int]
        self.lib.CH346CloseDevice.restype = ctypes.c_bool

        self.lib.CH34xSetTimeout.argtypes = [ctypes.c_int, ctypes.c_uint32, ctypes.c_uint32]
        self.lib.CH34xSetTimeout.restype = ctypes.c_bool

        self.lib.CH34x_GetDriverVersion.argtypes = [ctypes.c_int, ctypes.c_void_p]
        self.lib.CH34x_GetDriverVersion.restype = ctypes.c_bool

        self.lib.CH34x_GetChipType.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_int)]
        self.lib.CH34x_GetChipType.restype = ctypes.c_bool

        self.lib.CH34X_GetDeviceID.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_uint32)]
        self.lib.CH34X_GetDeviceID.restype = ctypes.c_bool

        self.lib.CH346_GetMode.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_uint8)]
        self.lib.CH346_GetMode.restype = ctypes.c_bool

        self.lib.CH346_SlaveInit.argtypes = [ctypes.c_int]
        self.lib.CH346_SlaveInit.restype = ctypes.c_bool

        self.lib.CH346_Slave_Control.argtypes = [ctypes.c_int, ctypes.c_bool]
        self.lib.CH346_Slave_Control.restype = ctypes.c_bool

        self.lib.CH346_Slave_QueryData.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_uint32)]
        self.lib.CH346_Slave_QueryData.restype = ctypes.c_bool

        self.lib.CH346_Slave_FIFOReset.argtypes = [ctypes.c_int]
        self.lib.CH346_Slave_FIFOReset.restype = ctypes.c_bool

        self.lib.CH346_Slave_ReadData.argtypes = [ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]
        self.lib.CH346_Slave_ReadData.restype = ctypes.c_bool

    def open_device(self, device_path: str) -> int:
        fd = self.lib.CH346OpenDevice(device_path.encode("utf-8"))
        if fd < 0:
            raise CH346Error(f"CH346OpenDevice failed for {device_path}")
        return fd

    def close_device(self, fd: int) -> None:
        self.lib.CH346CloseDevice(fd)

    def set_timeout(self, fd: int, write_timeout_ms: int, read_timeout_ms: int) -> None:
        if not self.lib.CH34xSetTimeout(fd, write_timeout_ms, read_timeout_ms):
            raise CH346Error("CH34xSetTimeout failed")

    def get_driver_version(self, fd: int) -> str:
        buffer = ctypes.create_string_buffer(100)
        if not self.lib.CH34x_GetDriverVersion(fd, ctypes.byref(buffer)):
            raise CH346Error("CH34x_GetDriverVersion failed")
        return buffer.value.decode("utf-8", errors="ignore")

    def get_chip_type(self, fd: int) -> int:
        chip_type = ctypes.c_int()
        if not self.lib.CH34x_GetChipType(fd, ctypes.byref(chip_type)):
            raise CH346Error("CH34x_GetChipType failed")
        return chip_type.value

    def get_device_id(self, fd: int) -> Tuple[int, int]:
        dev_id = ctypes.c_uint32()
        if not self.lib.CH34X_GetDeviceID(fd, ctypes.byref(dev_id)):
            raise CH346Error("CH34X_GetDeviceID failed")
        vendor_id = dev_id.value & 0xFFFF
        product_id = (dev_id.value >> 16) & 0xFFFF
        return vendor_id, product_id

    def get_mode(self, fd: int) -> int:
        mode = ctypes.c_uint8()
        if not self.lib.CH346_GetMode(fd, ctypes.byref(mode)):
            raise CH346Error("CH346_GetMode failed")
        return mode.value

    def slave_init(self, fd: int) -> None:
        if not self.lib.CH346_SlaveInit(fd):
            raise CH346Error("CH346_SlaveInit failed")

    def slave_control(self, fd: int, enable: bool) -> None:
        if not self.lib.CH346_Slave_Control(fd, enable):
            raise CH346Error(f"CH346_Slave_Control({enable}) failed")

    def slave_query_data(self, fd: int) -> int:
        available = ctypes.c_uint32()
        if not self.lib.CH346_Slave_QueryData(fd, ctypes.byref(available)):
            raise CH346Error("CH346_Slave_QueryData failed")
        return int(available.value)

    def slave_fifo_reset(self, fd: int) -> None:
        if not self.lib.CH346_Slave_FIFOReset(fd):
            raise CH346Error("CH346_Slave_FIFOReset failed")

    def slave_read_data(self, fd: int, length: int) -> bytes:
        buffer = (ctypes.c_ubyte * length)()
        read_length = ctypes.c_uint32(length)
        if not self.lib.CH346_Slave_ReadData(fd, buffer, ctypes.byref(read_length)):
            raise CH346Error("CH346_Slave_ReadData failed")
        return bytes(buffer[: read_length.value])

    def read_device_info(self, fd: int) -> DeviceInfo:
        driver_version = self.get_driver_version(fd)
        chip_type = self.get_chip_type(fd)
        vendor_id, product_id = self.get_device_id(fd)
        mode = self.get_mode(fd)
        return DeviceInfo(
            driver_version=driver_version,
            chip_type=chip_type,
            vendor_id=vendor_id,
            product_id=product_id,
            mode=mode,
        )
