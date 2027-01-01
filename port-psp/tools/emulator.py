"""Starts a test copy of PPSSPP so that nobody at the PC notices: its windows are on a desktop of their own, which is never shown and cannot take
the keyboard, and it makes no sound. With VISIBLE=1 in the environment it is an ordinary window with sound.

The sound's timing stays as it is: only the volume is 0."""
import ctypes, os, re, subprocess

BELOW_NORMAL = 0x4000
DESKTOP = "OpenSpiraTests"
s_desktop = None  # it goes when the last program on it has ended and this handle is closed


def quiet(): return os.name == "nt" and os.environ.get("VISIBLE", "0") in ("", "0")


def settings(folder, software=True):
    """always the 333 MHz of a PSP; the software renderer is the nearest to the GE. HARDWARE=1 in the environment is for faults that only the others have,
    MODEL=0 for a PSP-1000 with its 32 MB"""
    ini = os.path.join(folder, "memstick", "PSP", "SYSTEM", "ppsspp.ini")
    text = open(ini, encoding="utf-8-sig").read()
    change = {"CPUSpeed": "333", "PSPModel": os.environ.get("MODEL", "1"), "GameVolume": "0" if quiet() else "100", "UIVolume": "0" if quiet() else "75", "AchievementVolume": "0" if quiet() else "75",
              "GamePreviewVolume": "0" if quiet() else "75", "PauseOnLostFocus": "False", "PauseWhenMinimized": "False"}
    if software:
        change["SoftwareRenderer"] = "False" if os.environ.get("HARDWARE") == "1" else "True"
    for key, value in change.items():
        text = re.sub(r"^%s = .*" % key, "%s = %s" % (key, value), text, flags=re.M)
    open(ini, "w", encoding="utf-8-sig").write(text)


class Hidden:
    """as much of subprocess.Popen as the tests need; Popen cannot name a desktop"""
    def __init__(self, command, folder):
        from ctypes import wintypes as w

        class Startup(ctypes.Structure):
            _fields_ = [("cb", w.DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR), ("numbers", w.DWORD * 8), ("show", w.WORD),
                        ("size", w.WORD), ("data", ctypes.c_void_p), ("handles", w.HANDLE * 3)]

        class Process(ctypes.Structure):
            _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE), ("pid", w.DWORD), ("tid", w.DWORD)]

        global s_desktop
        user, self.kernel = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("kernel32", use_last_error=True)
        user.CreateDesktopW.restype = w.HANDLE
        user.CreateDesktopW.argtypes = [w.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, w.DWORD, w.DWORD, ctypes.c_void_p]
        self.kernel.CreateProcessW.argtypes = [w.LPCWSTR, w.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, w.BOOL, w.DWORD, ctypes.c_void_p, w.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p]
        self.kernel.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
        self.kernel.TerminateProcess.argtypes = [w.HANDLE, w.UINT]
        self.kernel.GetExitCodeProcess.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
        self.kernel.CloseHandle.argtypes = [w.HANDLE]
        s_desktop = s_desktop or user.CreateDesktopW(DESKTOP, None, None, 0, 0x10000000, None)
        if not s_desktop:
            raise ctypes.WinError(ctypes.get_last_error())
        start, made = Startup(), Process()
        start.cb, start.desktop = ctypes.sizeof(start), DESKTOP
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
        if not self.kernel.CreateProcessW(None, line, None, None, False, BELOW_NORMAL, None, folder, ctypes.byref(start), ctypes.byref(made)):
            raise ctypes.WinError(ctypes.get_last_error())
        self.kernel.CloseHandle(made.thread)
        self.handle, self.pid, self.returncode = made.process, made.pid, None

    def poll(self):
        if self.returncode is None and self.kernel.WaitForSingleObject(self.handle, 0) == 0:
            code = ctypes.c_ulong()
            self.kernel.GetExitCodeProcess(self.handle, ctypes.byref(code))
            self.returncode = code.value
        return self.returncode

    def wait(self, timeout=None):
        if self.returncode is None and self.kernel.WaitForSingleObject(self.handle, 0xFFFFFFFF if timeout is None else int(timeout * 1000)) != 0:
            raise subprocess.TimeoutExpired("PPSSPP", timeout)
        return self.poll()

    def terminate(self):
        if self.poll() is None:
            self.kernel.TerminateProcess(self.handle, 1)

    kill = terminate


def start(folder, eboot):
    command = [os.path.join(folder, "PPSSPPWindows64.exe"), eboot]
    if quiet():
        return Hidden(command, folder)
    return subprocess.Popen(command, cwd=folder, stdout=subprocess.DEVNULL, creationflags=BELOW_NORMAL if os.name == "nt" else 0)
