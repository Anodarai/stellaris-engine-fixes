"""Launch a Windows game with STARTUPINFO.lpDesktop, which subprocess does not expose."""

import _winapi
from contextlib import contextmanager
import ctypes as C
from ctypes import wintypes as W
import os
import subprocess


class StartupInfo(C.Structure):
    _fields_ = [("cb", W.DWORD), ("reserved", W.LPWSTR), ("desktop", W.LPWSTR), ("title", W.LPWSTR),
                ("x", W.DWORD), ("y", W.DWORD), ("width", W.DWORD), ("height", W.DWORD),
                ("x_chars", W.DWORD), ("y_chars", W.DWORD), ("fill", W.DWORD), ("flags", W.DWORD),
                ("show", W.WORD), ("reserved_size", W.WORD), ("reserved_data", C.c_void_p),
                ("stdin", W.HANDLE), ("stdout", W.HANDLE), ("stderr", W.HANDLE)]


class Process(C.Structure):
    _fields_ = [("handle", W.HANDLE), ("thread", W.HANDLE), ("pid", W.DWORD), ("tid", W.DWORD)]

    def wait(self, timeout):
        if _winapi.WaitForSingleObject(self.handle, int(timeout * 1000)) == _winapi.WAIT_TIMEOUT:
            raise subprocess.TimeoutExpired("stellaris.exe", timeout)
        self.returncode = _winapi.GetExitCodeProcess(self.handle)
        return self.returncode

    def poll(self):
        try:
            return self.wait(0)
        except subprocess.TimeoutExpired:
            return None

    def kill(self):
        _winapi.TerminateProcess(self.handle, 1)


@contextmanager
def private_game(command, cwd, env):
    user32 = C.WinDLL("user32", use_last_error=True)
    user32.CreateDesktopW.argtypes = (W.LPCWSTR, W.LPCWSTR, C.c_void_p, W.DWORD, W.DWORD, C.c_void_p)
    user32.CreateDesktopW.restype = W.HANDLE
    user32.CloseDesktop.argtypes = (W.HANDLE,)
    name = f"SEF-Bench-{os.getpid()}"
    desktop = user32.CreateDesktopW(name, None, None, 0, 0x01FF, None)
    if not desktop:
        raise C.WinError(C.get_last_error())
    try:
        kernel = C.WinDLL("kernel32", use_last_error=True)
        kernel.CreateProcessW.argtypes = (W.LPCWSTR, W.LPWSTR, C.c_void_p, C.c_void_p, W.BOOL, W.DWORD,
                                         C.c_void_p, W.LPCWSTR, C.POINTER(StartupInfo), C.POINTER(Process))
        startup = StartupInfo(cb=C.sizeof(StartupInfo), desktop=name)
        process = Process()
        args = C.create_unicode_buffer(subprocess.list2cmdline(command))
        block = C.create_unicode_buffer("\0".join(f"{k}={v}" for k, v in sorted(env.items(),
                                        key=lambda item: item[0].upper())) + "\0")
        if not kernel.CreateProcessW(command[0], args, None, None, False, 0x400, block, str(cwd),
                                     C.byref(startup), C.byref(process)):  # CREATE_UNICODE_ENVIRONMENT
            raise C.WinError(C.get_last_error())
        try:
            yield process, desktop
        finally:
            _winapi.CloseHandle(process.thread)
            _winapi.CloseHandle(process.handle)
    finally:
        user32.CloseDesktop(desktop)
