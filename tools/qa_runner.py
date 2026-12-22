#!/usr/bin/env python3
"""Run a Windows executable on an isolated hidden Win32 desktop for QA.

    python tools/qa_runner.py --exe path/to/game.exe
    python tools/qa_runner.py --exe path/to/game.exe --timeout 30 --log loader.log
    python tools/qa_runner.py --exe path/to/game.exe --steam-appid 123456 --dry-run
    python tools/qa_runner.py --exe path/to/game.exe --visible --extra-arg -windowed

Creates a dedicated hidden Win32 desktop (CreateDesktopW) by default, launches
the target executable onto it via CreateProcessW, waits up to --timeout seconds,
sends WM_CLOSE to windows owned by the spawned process, terminates only that
spawned child process as a last resort, and always closes handles in finally.
Refuses to launch if the executable is missing or if another process with the
same basename is already running. Pure Python standard library (ctypes only).
"""

from __future__ import annotations

import argparse
from contextlib import contextmanager
import ctypes
from dataclasses import dataclass
import os
import pathlib
import subprocess
import sys
from typing import Iterator

if sys.platform == "win32":
    from ctypes import wintypes

DEFAULT_TIMEOUT_SECONDS = 60.0
DEFAULT_GRACE_PERIOD_SECONDS = 5.0
DEFAULT_TERMINATE_WAIT_MS = 2000
DEFAULT_DESKTOP_NAME = "CrabeQA_Hidden"
STEAM_APPID_FILENAME = "steam_appid.txt"

# Win32 constants
MAX_PATH = 260
TH32CS_SNAPPROCESS = 0x00000002
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

DESKTOP_ALL_ACCESS = 0x01FF
STARTF_USESHOWWINDOW = 0x00000001
SW_HIDE = 0
SW_SHOWNORMAL = 1

WAIT_OBJECT_0 = 0x00000000
WAIT_TIMEOUT = 0x00000102
WM_CLOSE = 0x0010


if sys.platform == "win32":

    class PROCESSENTRY32W(ctypes.Structure):
        _fields_ = [
            ("dwSize", wintypes.DWORD),
            ("cntUsage", wintypes.DWORD),
            ("th32ProcessID", wintypes.DWORD),
            ("th32DefaultHeapID", ctypes.c_size_t),
            ("th32ModuleID", wintypes.DWORD),
            ("cntThreads", wintypes.DWORD),
            ("th32ParentProcessID", wintypes.DWORD),
            ("pcPriClassBase", wintypes.LONG),
            ("dwFlags", wintypes.DWORD),
            ("szExeFile", wintypes.WCHAR * MAX_PATH),
        ]

    class STARTUPINFOW(ctypes.Structure):
        _fields_ = [
            ("cb", wintypes.DWORD),
            ("lpReserved", wintypes.LPWSTR),
            ("lpDesktop", wintypes.LPWSTR),
            ("lpTitle", wintypes.LPWSTR),
            ("dwX", wintypes.DWORD),
            ("dwY", wintypes.DWORD),
            ("dwXSize", wintypes.DWORD),
            ("dwYSize", wintypes.DWORD),
            ("dwXCountChars", wintypes.DWORD),
            ("dwYCountChars", wintypes.DWORD),
            ("dwFillAttribute", wintypes.DWORD),
            ("dwFlags", wintypes.DWORD),
            ("wShowWindow", wintypes.WORD),
            ("cbReserved2", wintypes.WORD),
            ("lpReserved2", ctypes.POINTER(wintypes.BYTE)),
            ("hStdInput", wintypes.HANDLE),
            ("hStdOutput", wintypes.HANDLE),
            ("hStdError", wintypes.HANDLE),
        ]

    class PROCESS_INFORMATION(ctypes.Structure):
        _fields_ = [
            ("hProcess", wintypes.HANDLE),
            ("hThread", wintypes.HANDLE),
            ("dwProcessId", wintypes.DWORD),
            ("dwThreadId", wintypes.DWORD),
        ]

    WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)


@dataclass(frozen=True)
class LaunchConfig:
    """Validated launch configuration for a QA runner invocation."""

    exe_path: pathlib.Path
    cwd: pathlib.Path
    timeout: float
    desktop_name: str
    visible: bool
    steam_appid: str | None
    log_path: pathlib.Path | None
    extra_args: tuple[str, ...]
    dry_run: bool


@dataclass(frozen=True)
class RunResult:
    """Outcome of executing a target process."""

    pid: int
    exit_code: int
    timed_out: bool
    closed_gracefully: bool
    terminated: bool


def _load_win32_apis() -> tuple[ctypes.WinDLL, ctypes.WinDLL]:
    """Load kernel32 and user32 with explicit prototypes for 32/64-bit safety."""
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    user32 = ctypes.WinDLL("user32", use_last_error=True)

    kernel32.CreateToolhelp32Snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
    kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE

    kernel32.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
    kernel32.Process32FirstW.restype = wintypes.BOOL

    kernel32.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
    kernel32.Process32NextW.restype = wintypes.BOOL

    kernel32.CreateProcessW.argtypes = [
        wintypes.LPCWSTR,
        wintypes.LPWSTR,
        ctypes.c_void_p,
        ctypes.c_void_p,
        wintypes.BOOL,
        wintypes.DWORD,
        ctypes.c_void_p,
        wintypes.LPCWSTR,
        ctypes.POINTER(STARTUPINFOW),
        ctypes.POINTER(PROCESS_INFORMATION),
    ]
    kernel32.CreateProcessW.restype = wintypes.BOOL

    kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel32.WaitForSingleObject.restype = wintypes.DWORD

    kernel32.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
    kernel32.TerminateProcess.restype = wintypes.BOOL

    kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    kernel32.GetExitCodeProcess.restype = wintypes.BOOL

    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel32.CloseHandle.restype = wintypes.BOOL

    user32.CreateDesktopW.argtypes = [
        wintypes.LPCWSTR,
        wintypes.LPCWSTR,
        ctypes.c_void_p,
        wintypes.DWORD,
        wintypes.DWORD,
        ctypes.c_void_p,
    ]
    user32.CreateDesktopW.restype = wintypes.HANDLE

    user32.CloseDesktop.argtypes = [wintypes.HANDLE]
    user32.CloseDesktop.restype = wintypes.BOOL

    user32.EnumDesktopWindows.argtypes = [wintypes.HANDLE, WNDENUMPROC, wintypes.LPARAM]
    user32.EnumDesktopWindows.restype = wintypes.BOOL

    user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
    user32.EnumWindows.restype = wintypes.BOOL

    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.GetWindowThreadProcessId.restype = wintypes.DWORD

    user32.PostMessageW.argtypes = [
        wintypes.HWND,
        wintypes.UINT,
        wintypes.WPARAM,
        wintypes.LPARAM,
    ]
    user32.PostMessageW.restype = wintypes.BOOL

    return kernel32, user32


def find_running_pids_by_name(exe_name: str) -> list[int]:
    """Return PIDs of running processes whose basename matches ``exe_name``."""
    if sys.platform != "win32":
        return []

    target = exe_name.lower()
    kernel32, _ = _load_win32_apis()
    snapshot = kernel32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    if not snapshot or snapshot == INVALID_HANDLE_VALUE:
        err = ctypes.get_last_error()
        raise OSError(err, f"CreateToolhelp32Snapshot failed (Win32 error {err})")

    pids: list[int] = []
    try:
        entry = PROCESSENTRY32W()
        entry.dwSize = ctypes.sizeof(PROCESSENTRY32W)
        ok = kernel32.Process32FirstW(snapshot, ctypes.byref(entry))
        while ok:
            if entry.szExeFile.lower() == target:
                pids.append(int(entry.th32ProcessID))
            ok = kernel32.Process32NextW(snapshot, ctypes.byref(entry))
    finally:
        kernel32.CloseHandle(snapshot)

    return pids


@contextmanager
def managed_steam_appid(cwd: pathlib.Path, app_id: str | None) -> Iterator[bool]:
    """Temporarily create ``steam_appid.txt`` in ``cwd`` if not already present.

    Yields ``True`` if this context created the file (and will remove it on
    exit), or ``False`` if ``app_id`` was omitted or a pre-existing file was
    preserved untouched.
    """
    if app_id is None:
        yield False
        return

    appid_path = cwd / STEAM_APPID_FILENAME
    created = False
    try:
        with appid_path.open("x", encoding="ascii") as fh:
            fh.write(f"{app_id}\n")
        created = True
    except FileExistsError:
        created = False

    try:
        yield created
    finally:
        if created:
            try:
                appid_path.unlink()
            except FileNotFoundError:
                pass


@contextmanager
def managed_steam_env(app_id: str | None) -> Iterator[None]:
    """Temporarily set ``SteamAppId`` in the process environment if requested."""
    if app_id is None:
        yield
        return

    previous = os.environ.get("SteamAppId")
    os.environ["SteamAppId"] = app_id
    try:
        yield
    finally:
        if previous is None:
            os.environ.pop("SteamAppId", None)
        else:
            os.environ["SteamAppId"] = previous


def _post_wm_close_to_pid(
    user32: ctypes.WinDLL,
    pid: int,
    desktop_handle: int | None,
) -> int:
    """Post WM_CLOSE to all top-level windows belonging to ``pid``."""
    posted = 0

    def _callback(hwnd: int, _lparam: int) -> bool:
        nonlocal posted
        owner_pid = wintypes.DWORD(0)
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner_pid))
        if owner_pid.value == pid:
            if user32.PostMessageW(hwnd, WM_CLOSE, 0, 0):
                posted += 1
        return True

    callback = WNDENUMPROC(_callback)
    if desktop_handle is not None:
        user32.EnumDesktopWindows(desktop_handle, callback, 0)
    else:
        user32.EnumWindows(callback, 0)
    return posted


def _get_exit_code(kernel32: ctypes.WinDLL, process_handle: int) -> int:
    exit_code = wintypes.DWORD(0)
    if kernel32.GetExitCodeProcess(process_handle, ctypes.byref(exit_code)):
        return int(exit_code.value)
    return -1


def run_on_desktop(
    config: LaunchConfig,
    grace_period: float = DEFAULT_GRACE_PERIOD_SECONDS,
) -> RunResult:
    """Launch ``config.exe_path`` on an isolated desktop (or current if visible)."""
    if sys.platform != "win32":
        raise RuntimeError("qa_runner: Win32 desktop launch requires Windows")

    kernel32, user32 = _load_win32_apis()

    desktop_handle: int | None = None
    proc_info = PROCESS_INFORMATION()
    cmdline_str = subprocess.list2cmdline([str(config.exe_path), *config.extra_args])
    cmdline_buf = ctypes.create_unicode_buffer(cmdline_str)

    try:
        if not config.visible:
            desktop_handle = user32.CreateDesktopW(
                config.desktop_name,
                None,
                None,
                0,
                DESKTOP_ALL_ACCESS,
                None,
            )
            if not desktop_handle:
                err = ctypes.get_last_error()
                raise OSError(err, f"CreateDesktopW('{config.desktop_name}') failed (Win32 error {err})")

        startup = STARTUPINFOW()
        startup.cb = ctypes.sizeof(STARTUPINFOW)
        startup.dwFlags = STARTF_USESHOWWINDOW
        if config.visible:
            startup.lpDesktop = None
            startup.wShowWindow = SW_SHOWNORMAL
        else:
            startup.lpDesktop = config.desktop_name
            startup.wShowWindow = SW_HIDE

        with managed_steam_appid(config.cwd, config.steam_appid) as created_appid, managed_steam_env(
            config.steam_appid
        ):
            if config.steam_appid is not None:
                if created_appid:
                    print(f"qa_runner: created temporary {config.cwd / STEAM_APPID_FILENAME}")
                else:
                    print(f"qa_runner: preserving existing {config.cwd / STEAM_APPID_FILENAME}")

            ok = kernel32.CreateProcessW(
                str(config.exe_path),
                cmdline_buf,
                None,
                None,
                False,
                0,
                None,
                str(config.cwd),
                ctypes.byref(startup),
                ctypes.byref(proc_info),
            )
            if not ok:
                err = ctypes.get_last_error()
                raise OSError(err, f"CreateProcessW failed (Win32 error {err})")

            pid = int(proc_info.dwProcessId)
            timeout_ms = max(1, int(config.timeout * 1000))
            wait_rc = kernel32.WaitForSingleObject(proc_info.hProcess, timeout_ms)

            if wait_rc == WAIT_OBJECT_0:
                return RunResult(
                    pid=pid,
                    exit_code=_get_exit_code(kernel32, proc_info.hProcess),
                    timed_out=False,
                    closed_gracefully=True,
                    terminated=False,
                )

            if wait_rc != WAIT_TIMEOUT:
                err = ctypes.get_last_error()
                raise OSError(err, f"WaitForSingleObject failed (rc={wait_rc}, Win32 error {err})")

            # Timeout reached: request graceful shutdown via WM_CLOSE first.
            windows_notified = _post_wm_close_to_pid(user32, pid, desktop_handle)
            print(
                f"qa_runner: timeout ({config.timeout:.1f}s) reached for PID {pid}; "
                f"sent WM_CLOSE to {windows_notified} window(s)"
            )

            grace_ms = max(1, int(grace_period * 1000))
            grace_rc = kernel32.WaitForSingleObject(proc_info.hProcess, grace_ms)
            if grace_rc == WAIT_OBJECT_0:
                return RunResult(
                    pid=pid,
                    exit_code=_get_exit_code(kernel32, proc_info.hProcess),
                    timed_out=True,
                    closed_gracefully=True,
                    terminated=False,
                )

            # Last resort: terminate only our own spawned child process handle.
            print(f"qa_runner: PID {pid} did not exit after grace period; terminating child process")
            kernel32.TerminateProcess(proc_info.hProcess, 1)
            kernel32.WaitForSingleObject(proc_info.hProcess, DEFAULT_TERMINATE_WAIT_MS)
            return RunResult(
                pid=pid,
                exit_code=_get_exit_code(kernel32, proc_info.hProcess),
                timed_out=True,
                closed_gracefully=False,
                terminated=True,
            )
    finally:
        if proc_info.hThread:
            kernel32.CloseHandle(proc_info.hThread)
        if proc_info.hProcess:
            kernel32.CloseHandle(proc_info.hProcess)
        if desktop_handle:
            user32.CloseDesktop(desktop_handle)


def format_launch_plan(config: LaunchConfig) -> str:
    """Format a human-readable launch plan for --dry-run output."""
    mode = "visible (current desktop)" if config.visible else f"hidden desktop '{config.desktop_name}'"
    cmdline = subprocess.list2cmdline([str(config.exe_path), *config.extra_args])
    lines = [
        "qa_runner: dry-run launch plan",
        f"  exe: {config.exe_path}",
        f"  cwd: {config.cwd}",
        f"  command: {cmdline}",
        f"  desktop: {mode}",
        f"  timeout: {config.timeout:.1f}s",
    ]
    if config.steam_appid is not None:
        appid_path = config.cwd / STEAM_APPID_FILENAME
        action = "preserve existing" if appid_path.exists() else "create temporary and remove"
        lines.append(f"  steam_appid: {config.steam_appid} ({action} {appid_path})")
    if config.log_path is not None:
        lines.append(f"  log: {config.log_path}")
    return "\n".join(lines)


def summarize_log(log_path: pathlib.Path) -> None:
    """Print a compact summary of ``log_path`` using sibling ``log_summary.py`` if available."""
    if not log_path.is_file():
        print(f"qa_runner: log file not found, skipping summary: {log_path}")
        return

    tools_dir = str(pathlib.Path(__file__).resolve().parent)
    added_path = False
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
        added_path = True

    try:
        import log_summary  # type: ignore[import-not-found]
    except ImportError:
        print(f"qa_runner: log_summary.py not available; skipping summary for {log_path}")
        return
    finally:
        if added_path:
            try:
                sys.path.remove(tools_dir)
            except ValueError:
                pass

    session = log_summary.read_latest_session_lines(log_path)
    for line in log_summary.build_summary_lines(log_path=log_path, result=session):
        print(line)


def _normalize_extra_arg_tokens(argv: list[str] | None) -> list[str] | None:
    """Allow '--extra-arg -flag' by rewriting it to '--extra-arg=-flag'."""
    if argv is None:
        return None
    normalized: list[str] = []
    idx = 0
    end_of_options = False
    while idx < len(argv):
        token = argv[idx]
        if end_of_options:
            normalized.append(token)
            idx += 1
            continue
        if token == "--":
            end_of_options = True
            normalized.append(token)
            idx += 1
            continue
        if token == "--extra-arg" and idx + 1 < len(argv):
            normalized.append(f"--extra-arg={argv[idx + 1]}")
            idx += 2
            continue
        normalized.append(token)
        idx += 1
    return normalized


class _QaArgParser(argparse.ArgumentParser):
    def parse_known_args(self, args=None, namespace=None):
        if args is None:
            args = sys.argv[1:]
        return super().parse_known_args(_normalize_extra_arg_tokens(list(args)), namespace)


def build_arg_parser() -> argparse.ArgumentParser:
    parser = _QaArgParser(
        description="Run a Windows executable on an isolated hidden Win32 desktop for QA."
    )
    parser.add_argument(
        "--exe",
        required=True,
        help="Path to the target executable to launch.",
    )
    parser.add_argument(
        "--cwd",
        default=None,
        help="Working directory for the child process (default: parent directory of --exe).",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=DEFAULT_TIMEOUT_SECONDS,
        help=f"Seconds to wait before sending WM_CLOSE (default: {DEFAULT_TIMEOUT_SECONDS:g}).",
    )
    parser.add_argument(
        "--desktop-name",
        default=DEFAULT_DESKTOP_NAME,
        help=f"Hidden Win32 desktop name (default: {DEFAULT_DESKTOP_NAME}).",
    )
    parser.add_argument(
        "--steam-appid",
        default=None,
        help=f"Optional Steam AppID; creates temporary {STEAM_APPID_FILENAME} if absent.",
    )
    parser.add_argument(
        "--visible",
        action="store_true",
        help="Launch visibly on the current desktop instead of a hidden desktop.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate arguments and print the launch plan without starting the process.",
    )
    parser.add_argument(
        "--log",
        default=None,
        help="Optional path to loader.log to summarize after exit via tools/log_summary.py.",
    )
    parser.add_argument(
        "--extra-arg",
        dest="extra_args",
        action="append",
        default=[],
        help="Additional argument passed to the target executable (repeatable).",
    )
    return parser


def validate_args(args: argparse.Namespace) -> LaunchConfig:
    """Validate parsed CLI arguments and return a normalized ``LaunchConfig``."""
    if args.timeout <= 0:
        raise ValueError("--timeout must be greater than 0")
    if not args.visible and not args.desktop_name.strip():
        raise ValueError("--desktop-name must not be empty")

    steam_appid: str | None = None
    if args.steam_appid is not None:
        stripped = args.steam_appid.strip()
        if not stripped.isdigit():
            raise ValueError(f"--steam-appid must be numeric, got: {args.steam_appid!r}")
        steam_appid = stripped

    exe_path = pathlib.Path(args.exe).resolve()
    if not exe_path.is_file():
        raise FileNotFoundError(f"executable not found: {exe_path}")

    cwd = pathlib.Path(args.cwd).resolve() if args.cwd is not None else exe_path.parent
    if not cwd.is_dir():
        raise NotADirectoryError(f"working directory not found: {cwd}")

    log_path = pathlib.Path(args.log).resolve() if args.log is not None else None

    return LaunchConfig(
        exe_path=exe_path,
        cwd=cwd,
        timeout=float(args.timeout),
        desktop_name=args.desktop_name.strip(),
        visible=bool(args.visible),
        steam_appid=steam_appid,
        log_path=log_path,
        extra_args=tuple(args.extra_args),
        dry_run=bool(args.dry_run),
    )


def main(argv: list[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    try:
        config = validate_args(args)
    except (ValueError, FileNotFoundError, NotADirectoryError) as exc:
        print(f"qa_runner: {exc}", file=sys.stderr)
        return 2

    try:
        running_pids = find_running_pids_by_name(config.exe_path.name)
    except OSError as exc:
        print(f"qa_runner: process check failed: {exc}", file=sys.stderr)
        return 1

    if running_pids:
        pid_list = ", ".join(str(pid) for pid in running_pids)
        print(
            f"qa_runner: refusing to launch because '{config.exe_path.name}' is already running "
            f"(PID(s): {pid_list})",
            file=sys.stderr,
        )
        return 3

    if config.dry_run:
        print(format_launch_plan(config))
        return 0

    try:
        result = run_on_desktop(config)
    except (OSError, RuntimeError) as exc:
        print(f"qa_runner: {exc}", file=sys.stderr)
        return 1

    status = "timed out" if result.timed_out else "exited"
    if result.timed_out:
        detail = "closed gracefully via WM_CLOSE" if result.closed_gracefully else "terminated"
        print(f"qa_runner: PID {result.pid} {status} ({detail}, exit_code={result.exit_code})")
    else:
        print(f"qa_runner: PID {result.pid} {status} (exit_code={result.exit_code})")

    if config.log_path is not None:
        summarize_log(config.log_path)

    return 0 if (not result.timed_out or result.closed_gracefully) else 1


if __name__ == "__main__":
    sys.exit(main())
