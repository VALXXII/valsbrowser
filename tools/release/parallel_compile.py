"""Parallel compile for tools/release/build.py: one g++ -c per translation unit, then each program's link.

The plan (Plan) is built from the same command lines build.py used to run whole: [g++, *flags, *sources, *inputs, '-o',
output, *libs]. With jobs == 1 that command runs as it is, at once (the historical behaviour, line for line). Otherwise:
  - each source becomes [g++, *flags, '-c', source, '-o', <obj>/units/<program>/<source>.o]: the same flags, the same
    defines, so the same object the one-command build compiled into a temporary file;
  - a source is compiled once for several programs ONLY when their flags are strictly identical (the whole list, in
    order); otherwise once per program;
  - each link is [g++, *flags, *objects in the source order, *inputs, '-o', output, *libs]: the same link order;
  - a strip after a link runs once that link is done.
Scheduling: src/main.cpp (the longest unit) first, links as soon as their objects are there, then the other units, the
largest source first. Memory: a src/main.cpp compile peaks at 2.8-4.3 GB of commit, every other compile and link at 1.3 GB
or less (measured on 2026-11-27 for tests/update-integration/run_all.py, whose phase A uses the same three numbers and ran
on the release runner, 2 vCPUs / 8 GB, with one src/main.cpp compile and a light one beside it). The plan counts
HEAVY_GB / LIGHT_GB against the free physical memory less RESERVE_GB, measured when it starts, and never starts what does
not fit: never two src/main.cpp compiles at once below 7.5 GB free (alone, a task always starts: never stuck).
Output: each task prints its command line and its whole output when it ends (never interleaved). The first failure stops
the queue, ends the tasks still running (ours: every one runs in this build's Job Object, its compiler children too),
removes every output this plan writes (no half-built exe left as if it were good), prints the failing task's output last
and exits with its code.
"""
from __future__ import annotations
import os, subprocess, sys, time
from pathlib import Path

HEAVY_SOURCES = ('src/main.cpp',)
HEAVY_GB, LIGHT_GB, RESERVE_GB = 3.5, 1.0, 0.5   # the same as run_all.py


def default_jobs() -> int:
    return max(1, os.cpu_count() or 1)


def free_memory_gb() -> float:
    if os.name != 'nt':
        return 0.0
    import ctypes

    class Status(ctypes.Structure):
        _fields_ = [('dwLength', ctypes.c_ulong), ('dwMemoryLoad', ctypes.c_ulong), ('ullTotalPhys', ctypes.c_ulonglong),
                    ('ullAvailPhys', ctypes.c_ulonglong), ('ullTotalPageFile', ctypes.c_ulonglong), ('ullAvailPageFile', ctypes.c_ulonglong),
                    ('ullTotalVirtual', ctypes.c_ulonglong), ('ullAvailVirtual', ctypes.c_ulonglong), ('ullAvailExtendedVirtual', ctypes.c_ulonglong)]
    s = Status(); s.dwLength = ctypes.sizeof(s)
    return s.ullAvailPhys / 2**30 if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s)) else 0.0


class _Job:
    """A Job Object (kill on close): each task joins it suspended, before it runs anything, so its compiler children
    (cc1plus, as, ld) are in it too and end with it. No Job Object available: plain processes, ended one by one."""
    def __init__(self):
        self.h = None
        if os.name != 'nt':
            return
        import ctypes
        from ctypes import wintypes as W
        k32 = ctypes.WinDLL('kernel32', use_last_error=True)
        k32.CreateJobObjectW.restype = W.HANDLE
        k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, W.LPCWSTR]
        k32.SetInformationJobObject.argtypes = [W.HANDLE, ctypes.c_int, ctypes.c_void_p, W.DWORD]
        k32.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
        k32.TerminateJobObject.argtypes = [W.HANDLE, W.UINT]
        k32.CloseHandle.argtypes = [W.HANDLE]
        ntdll = ctypes.WinDLL('ntdll')
        ntdll.NtResumeProcess.argtypes = [W.HANDLE]

        class Basic(ctypes.Structure):
            _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64), ('LimitFlags', W.DWORD),
                        ('MinimumWorkingSetSize', ctypes.c_size_t), ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', W.DWORD),
                        ('Affinity', ctypes.c_size_t), ('PriorityClass', W.DWORD), ('SchedulingClass', W.DWORD)]

        class Extended(ctypes.Structure):
            _fields_ = [('BasicLimitInformation', Basic), ('IoInfo', ctypes.c_uint64 * 6), ('ProcessMemoryLimit', ctypes.c_size_t),
                        ('JobMemoryLimit', ctypes.c_size_t), ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]
        h = k32.CreateJobObjectW(None, None)
        if not h:
            return
        info = Extended(); info.BasicLimitInformation.LimitFlags = 0x2000   # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        if not k32.SetInformationJobObject(h, 9, ctypes.byref(info), ctypes.sizeof(info)):
            k32.CloseHandle(h)
            return
        self.h, self.k32, self.ntdll, self.W = h, k32, ntdll, W

    def start(self, cmd: list, **kw) -> subprocess.Popen:
        if self.h is None:
            return subprocess.Popen(cmd, **kw)
        proc = subprocess.Popen(cmd, creationflags=0x4, **kw)   # CREATE_SUSPENDED
        handle = self.W.HANDLE(int(proc._handle))
        # Refused (nested jobs on a very old Windows): the process still runs, ended by its own handle in stop().
        self.k32.AssignProcessToJobObject(self.h, handle)
        self.ntdll.NtResumeProcess(handle)
        return proc

    def stop(self, procs) -> None:
        if self.h is not None:
            self.k32.TerminateJobObject(self.h, 1)
        for proc in procs:
            if proc.poll() is None:
                proc.kill()
        for proc in procs:
            proc.wait()

    def close(self) -> None:
        if self.h is not None:
            self.k32.CloseHandle(self.h)
            self.h = None


class Task:
    def __init__(self, label: str, cmd: list, outputs: list, deps: list | None = None, heavy: bool = False,
                 kind: str = 'compile', weight: int = 0):
        self.label, self.cmd, self.outputs, self.deps = label, cmd, outputs, deps or []
        self.heavy, self.kind, self.weight = heavy, kind, weight
        self.done = False

    def cost(self) -> float:
        return HEAVY_GB if self.heavy else LIGHT_GB

    def rank(self):
        """Lower first: src/main.cpp, then links and strips (the critical path ends with them), then the largest source."""
        return (0 if self.heavy else 1 if self.kind != 'compile' else 2, -self.weight)


def _text(cmd: list) -> str:
    return ' '.join(str(c) for c in cmd)


def _say(data: bytes) -> None:
    """The compiler's bytes as they are (the console's code page cannot refuse them); text when stdout is not a file."""
    sys.stdout.flush()
    buffer = getattr(sys.stdout, 'buffer', None)
    if buffer is None:
        sys.stdout.write(data.decode('utf-8', errors='replace'))
    else:
        buffer.write(data)
        buffer.flush()


class Plan:
    """The build's compiles and links. jobs == 1: every call runs at once, the historical command line, through `run`."""
    def __init__(self, jobs: int, units_dir: Path, run, cwd: Path, env: dict | None = None, gxx: str | Path = 'g++',
                 memory_gb: float = 0.0):
        self.jobs, self.units_dir, self.run, self.cwd, self.env, self.gxx = max(1, jobs), units_dir, run, cwd, env, gxx
        self.memory_gb = memory_gb
        self.tasks: list[Task] = []
        self.units: dict = {}        # (source, flags) -> its compile Task
        self.unit_dirs: dict = {}    # flags -> the directory of their objects (the first program that compiled with them)
        self.last: dict = {}         # output path -> the last Task that writes it (link, then strip)
        self.started: list[str] = []  # the tasks' labels in the order they started

    def program(self, name: str, flags: list, sources: list, inputs: list, output: Path, libs: list) -> None:
        if self.jobs == 1:
            self.run([self.gxx, *flags, *sources, *inputs, '-o', output, *libs])
            return
        units = [self._unit(name, flags, s) for s in sources]
        link = Task(f'link {Path(output).name}', [self.gxx, *flags, *(u.outputs[0] for u in units), *inputs, '-o', output, *libs],
                    [Path(output)], units, kind='link')
        self.tasks.append(link)
        self.last[Path(output)] = link

    def _unit(self, program: str, flags: list, source: str) -> Task:
        key = (str(source), tuple(str(f) for f in flags))
        if key in self.units:
            return self.units[key]
        folder = self.unit_dirs.setdefault(key[1], program)
        obj = self.units_dir / folder / Path(source).with_suffix('.o')
        try:
            weight = (Path(self.cwd) / source).stat().st_size
        except OSError:
            weight = 0
        heavy = str(source).replace('\\', '/') in HEAVY_SOURCES
        task = Task(f'compile {source} ({folder})', [self.gxx, *flags, '-c', source, '-o', obj], [obj], heavy=heavy, weight=weight)
        self.units[key] = task
        self.tasks.append(task)
        return task

    def after(self, output: Path, cmd: list, label: str) -> None:
        """A command on `output` once the task writing it is done (a strip). jobs == 1: at once."""
        if self.jobs == 1:
            self.run(cmd)
            return
        output = Path(output)
        task = Task(label, cmd, [output], [self.last[output]], kind='post')
        self.tasks.append(task)
        self.last[output] = task

    def outputs(self) -> list:
        return [o for t in self.tasks for o in t.outputs]

    def remove_outputs(self) -> None:
        for path in self.outputs():
            try:
                Path(path).unlink()
            except OSError:
                pass

    def finish(self) -> None:
        """Runs everything planned (jobs > 1); returns when all of it succeeded, exits with the first failure's code."""
        if self.jobs == 1 or not self.tasks:
            return
        for path in self.outputs():
            Path(path).parent.mkdir(parents=True, exist_ok=True)
        logs = self.units_dir / 'logs'
        logs.mkdir(parents=True, exist_ok=True)
        free = self.memory_gb or (free_memory_gb() - RESERVE_GB)
        budget = max(HEAVY_GB, free)
        compiles = sum(1 for t in self.tasks if t.kind == 'compile')
        print(f'== parallel build: {compiles} compiles, {len(self.tasks) - compiles} links and strips, up to {self.jobs} at a time '
              f'within {budget:.1f} GB ({os.cpu_count()} logical processors)', flush=True)
        pending, running, failed = list(self.tasks), {}, None
        state = {'free': budget}
        job, start = _Job(), time.time()
        try:
            while pending or running:
                if failed is None:
                    while len(running) < self.jobs:
                        ready = sorted((t for t in pending if all(d.done for d in t.deps)), key=Task.rank)
                        task = next((t for t in ready if t.cost() <= state['free']), None)
                        if task is None and not running and ready:
                            task = ready[0]   # alone, a task always starts
                        if task is None:
                            break
                        pending.remove(task)
                        state['free'] -= task.cost()
                        log = logs / f'{len(self.tasks) - len(pending):03d}.log'
                        with open(log, 'wb') as sink:
                            proc = job.start([str(c) for c in task.cmd], cwd=self.cwd, env=self.env, stdout=sink,
                                             stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
                        running[proc] = (task, log, time.time())
                        self.started.append(task.label)
                    if not running and pending:
                        raise SystemExit('parallel build: tasks left that can never start (a dependency cycle)')
                ended = [p for p in running if p.poll() is not None]
                if not ended:
                    time.sleep(0.05)
                    continue
                for proc in ended:
                    task, log, begun = running.pop(proc)
                    state['free'] += task.cost()
                    output = log.read_bytes()
                    if proc.returncode != 0:
                        if failed is None:
                            failed = (task, proc.returncode, output)
                            job.stop(list(running))
                        continue
                    if failed is not None:
                        continue
                    task.done = True
                    _say(f'+ {_text(task.cmd)}\n'.encode())
                    if output.strip():
                        _say(output.rstrip() + b'\n')
                    print(f'  ({task.label}: {time.time() - begun:.1f} s)', flush=True)
                if failed is not None:
                    pending.clear()
        except BaseException:
            job.stop(list(running))
            self.remove_outputs()
            raise
        finally:
            job.close()
        if failed is not None:
            task, code, output = failed
            self.remove_outputs()
            _say(f'\n== the first failure: {task.label}\n+ {_text(task.cmd)}\n'.encode() + output.rstrip() + b'\n')
            print(f'FAILED ({code}): {task.label}; every output of this build removed', flush=True)
            raise SystemExit(code or 1)
        print(f'== parallel build done in {(time.time() - start) / 60:.1f} min', flush=True)
