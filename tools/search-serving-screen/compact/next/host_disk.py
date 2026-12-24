"""Whole-drive observations surrounding a QEMU run, not per-process attribution."""
import ctypes as c


class Raw(c.Structure):
    _fields_ = [("status", c.c_uint32), ("low_time", c.c_uint32),
                ("high_time", c.c_uint32), ("value", c.c_int64),
                ("second", c.c_int64), ("count", c.c_uint32)]


def check(status):
    if status:
        raise OSError("PDH error: 0x%08x" % (status & 0xffffffff))


class Drive:
    def __init__(self, instance):
        self.pdh = c.WinDLL("pdh")
        self.handle = c.c_void_p()
        self.counters = {}
        check(self.pdh.PdhOpenQueryW(None, c.c_size_t(0), c.byref(self.handle)))
        try:
            for tag, name in (("bytes","Disk Read Bytes/sec"),("reads","Disk Reads/sec"),
                              ("writes","Disk Write Bytes/sec")):
                key = "\\PhysicalDisk(" + instance + ")\\" + name
                counter = c.c_void_p()
                check(self.pdh.PdhAddEnglishCounterW(self.handle, c.c_wchar_p(key),
                                                    c.c_size_t(0),c.byref(counter)))
                self.counters[tag] = counter
        except Exception:
            self.close()
            raise

    def close(self):
        check(self.pdh.PdhCloseQuery(self.handle))

    def sample(self):
        check(self.pdh.PdhCollectQueryData(self.handle))
        values = {}
        for tag,counter in self.counters.items():
            raw = Raw()
            check(self.pdh.PdhGetRawCounterValue(counter,None,c.byref(raw)))
            if raw.status not in (0,1):
                raise ValueError("unavailable disk counter")
            values[tag] = raw.value
        return values
