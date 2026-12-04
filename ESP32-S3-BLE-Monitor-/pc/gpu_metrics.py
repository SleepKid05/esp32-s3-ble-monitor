"""NVIDIA NVML metrics. Missing/unsupported readings use -1, never a fake zero."""
import math


def valid_number(value, minimum, maximum):
    try:
        value = float(value)
    except (TypeError, ValueError, OverflowError):
        return -1.0
    return value if math.isfinite(value) and minimum <= value <= maximum else -1.0


class GpuReader:
    def __init__(self, index=0):
        self.api = None
        self.handle = None
        self.initialized = False
        self.name = "unavailable"
        self.reason = ""
        try:
            import pynvml  # Installed by the NVIDIA nvidia-ml-py distribution.
            self.api = pynvml
            pynvml.nvmlInit()
            self.initialized = True
            count = pynvml.nvmlDeviceGetCount()
            if not 0 <= index < count:
                raise ValueError(f"GPU index {index} outside available range 0..{count - 1}")
            self.handle = pynvml.nvmlDeviceGetHandleByIndex(index)
            try:
                name = pynvml.nvmlDeviceGetName(self.handle)
                self.name = name.decode("utf-8", errors="replace") if isinstance(name, bytes) else str(name)
            except pynvml.NVMLError:
                self.name = f"NVIDIA GPU {index}"
        except (ImportError, OSError, ValueError) as exc:
            self.reason = str(exc)
            self.handle = None
            self.close()
        except Exception as exc:
            # NVML init can fail when the NVIDIA driver/library is unavailable.
            self.reason = str(exc)
            self.handle = None
            self.close()

    def read(self):
        result = {"gpu": -1.0, "temp": -1.0, "vram_used": -1.0, "vram_total": -1.0}
        if self.handle is None:
            return result
        try:
            result["gpu"] = valid_number(self.api.nvmlDeviceGetUtilizationRates(self.handle).gpu, 0, 100)
        except self.api.NVMLError:
            pass
        try:
            result["temp"] = valid_number(
                self.api.nvmlDeviceGetTemperature(self.handle, self.api.NVML_TEMPERATURE_GPU), 0, 150
            )
        except self.api.NVMLError:
            pass
        try:
            memory = self.api.nvmlDeviceGetMemoryInfo(self.handle)
            used = valid_number(memory.used, 0, 2**50)
            total = valid_number(memory.total, 1, 2**50)
            if used >= 0 and total > 0 and used <= total:
                result["vram_used"] = used / 1024**2
                result["vram_total"] = total / 1024**2
        except self.api.NVMLError:
            pass
        return result

    def close(self):
        if self.initialized:
            try:
                self.api.nvmlShutdown()
            except self.api.NVMLError:
                pass
            self.initialized = False
        self.handle = None
