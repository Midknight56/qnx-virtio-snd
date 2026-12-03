import csv
from pathlib import Path
import re
from statistics import median
import subprocess
import sys


DEADLINE_NS = 20_000_000
SESSIONS = ("quiet", "loaded")


def driver_threads(driver, work):
    symbols = {}
    for line in subprocess.check_output(["nm", "-S", str(driver)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 4 and fields[-1] in ("play_worker", "irq_main"):
            symbols[fields[-1]] = (int(fields[0], 16), int(fields[1], 16))
    maps = (work / "driver-map.log").read_text()
    matches = re.findall(r"^\s+sndrv-ctrl-virtio_snd\.so\s+@([\da-f]+)\s", maps, re.M)
    if len(matches) != 1:
        raise ValueError("Driver address was not unique")
    base = int(matches[0], 16)
    stacks = re.findall(r"^\s*(\d+)-(\d+)\s+([\da-f:]+)\s",
                        (work / "driver-stacks.log").read_text(), re.M)
    pids = {pid for pid, _, _ in stacks}
    if len(pids) != 1:
        raise ValueError("Driver process was not unique")
    ids = []
    for name in ("play_worker", "irq_main"):
        if name not in symbols:
            raise ValueError(f"No driver symbol for {name}")
        start, size = symbols[name]
        matches = []
        for _, tid, stack in stacks:
            if any(base + start <= int(pc, 16) < base + start + size for pc in stack.split(":")):
                matches.append(int(tid))
        if len(matches) != 1:
            raise ValueError(f"Driver thread for {name} was not unique")
        ids.extend(matches)
    print(pids.pop(), *ids)


def check(count, work):
    events = {}
    for line in (work / "service.log").read_text().splitlines():
        if not line.startswith("chime ") or len(line.split()) != 5:
            continue
        _, serial, name, event, ns = line.split()
        if name != "warn" or event not in ("arrived", "first_queued", "first_return"):
            continue
        record = events.setdefault(int(serial), {})
        if event in record:
            raise ValueError(f"Duplicate {event} for request {serial}")
        record[event] = int(ns)

    passed = True
    serial = 0
    with (work / "rows.csv").open("w", newline="") as raw:
        rows = csv.writer(raw)
        rows.writerow(("session", "request", "path", "gap_ms", "accepted",
                       "arrived_ns", "first_queued_ns", "first_return_ns",
                       "start_ns", "within_20_ms"))
        for session in SESSIONS:
            delays = []
            lines = (work / f"{session}.log").read_text().splitlines()
            requests = [line.split()[1:] for line in lines if line.startswith("request ")]
            if len(requests) != count:
                raise ValueError(f"{session}: expected {count} requests, found {len(requests)}")
            for index, (request, path, gap, accepted) in enumerate(requests, 1):
                expected_path = "device" if index % 2 else "message"
                if int(request) != index or path != expected_path or not 100 <= int(gap) <= 400:
                    raise ValueError(f"{session}: invalid request row {index}")
                if accepted != "1":
                    raise ValueError(f"{session}: request {index} was not accepted")
                serial += 1
                arrived = events.get(serial, {}).get("arrived")
                queued = events.get(serial, {}).get("first_queued")
                returned = events.get(serial, {}).get("first_return")
                delay = None
                if queued is not None and (arrived is None or queued < arrived):
                    raise ValueError(f"{session}: invalid queue record for request {index}")
                if returned is not None:
                    if queued is None or returned < queued:
                        raise ValueError(f"{session}: invalid start for request {index}")
                    delay = returned - arrived
                    delays.append(delay)
                within = int(delay is not None and delay <= DEADLINE_NS)
                rows.writerow((session, request, path, gap, accepted, arrived, queued, returned,
                               delay, within))
            on_time = sum(delay <= DEADLINE_NS for delay in delays)
            worst = f"{max(delays) / 1e6:.3f} ms" if delays else "unavailable"
            middle = f"{median(delays) / 1e6:.3f} ms" if delays else "unavailable"
            print(f"{session}: asked {count}, started {len(delays)}, within 20 ms {on_time}, "
                  f"worst {worst}, median {middle}")
            passed &= len(delays) == count and on_time * 100 >= count * 99

    if set(events) != set(range(1, serial + 1)) or any("arrived" not in row for row in events.values()):
        raise ValueError("Service requests do not match accepted requests")
    print("PASS both sessions met the deadline rule" if passed else "FAIL chime deadline rule")
    return 0 if passed else 1


if __name__ == "__main__":
    try:
        if sys.argv[1] == "threads":
            driver_threads(Path(sys.argv[2]), Path(sys.argv[3]))
        else:
            sys.exit(check(int(sys.argv[1]), Path(sys.argv[2])))
    except (OSError, ValueError) as error:
        sys.exit(f"Chime deadline check: {error}")
