# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A program under a limit: when the time is up it is ended with everything it started, and what it left running when it ended
by itself goes too."""
import os
import signal
import subprocess

WINDOWS = os.name == "nt"
if WINDOWS:
    import ctypes
    from ctypes import wintypes

    KILL_ON_CLOSE, LIMITS, SUSPENDED = 0x2000, 9, 0x4
    kernel, ntdll = ctypes.WinDLL("kernel32", use_last_error=True), ctypes.WinDLL("ntdll")
    kernel.CreateJobObjectW.restype = wintypes.HANDLE
    kernel.SetInformationJobObject.argtypes = wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD
    kernel.AssignProcessToJobObject.argtypes = wintypes.HANDLE, wintypes.HANDLE
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    ntdll.NtResumeProcess.argtypes = (wintypes.HANDLE,)

    class Limits(ctypes.Structure):
        """JOBOBJECT_EXTENDED_LIMIT_INFORMATION."""
        _fields_ = [("times", ctypes.c_int64 * 2), ("flags", wintypes.DWORD), ("sets", ctypes.c_size_t * 2),
                    ("processes", wintypes.DWORD), ("affinity", ctypes.c_size_t), ("priority", wintypes.DWORD * 2),
                    ("io", ctypes.c_uint64 * 6), ("memory", ctypes.c_size_t * 4)]


class Tree:
    """A started program with everything below it."""

    def __init__(self, command, **options):
        if WINDOWS:
            self.job = kernel.CreateJobObjectW(None, None)
            limits = Limits(flags=KILL_ON_CLOSE)
            if not kernel.SetInformationJobObject(self.job, LIMITS, ctypes.byref(limits), ctypes.sizeof(limits)):
                raise ctypes.WinError(ctypes.get_last_error())
            # Asleep until it is in the job: what it starts first is in it as well.
            self.process = subprocess.Popen(command, creationflags=SUSPENDED | subprocess.CREATE_NO_WINDOW, **options)
            joined = kernel.AssignProcessToJobObject(self.job, int(self.process._handle))
            ntdll.NtResumeProcess(int(self.process._handle))
            if not joined:
                self.process.kill()
                raise ctypes.WinError(ctypes.get_last_error())
        else:
            self.process = subprocess.Popen(command, start_new_session=True, **options)

    def end(self):
        if WINDOWS:
            kernel.CloseHandle(self.job)
        else:
            try:
                os.killpg(self.process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        self.process.wait()


def run(command, limit, **options):
    """The exit code, or None when the limit ended it."""
    tree = Tree(command, stdin=subprocess.DEVNULL, **options)
    try:
        return tree.process.wait(limit)
    except subprocess.TimeoutExpired:
        return None
    finally:
        tree.end()
