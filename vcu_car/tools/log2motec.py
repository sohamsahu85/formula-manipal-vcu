#!/usr/bin/env python3
"""
log2motec.py - convert an event-driven CAN/telemetry CSV into a MoTeC-style CSV
(fixed sample rate, header block, channel names + units) for MoTeC i2.

STATUS
  .ld output (give the output file a .ld extension): LOADS in i2 Pro 1.1.6 -
      duration/date/comment show correctly in the log header bar. Channel values
      not yet eyeballed on a graph. Header scaffolding is copied from i2's own
      Sample.ld (--ld-template); the 124-byte channel record was checked against it.
  .csv output: UNVERIFIED; the "MoTeC CSV File" header is from memory. Prefer .ld.

Input shape (see can_data23.csv):
  - one row per CAN arrival, irregular times, every column holds the LAST value
  - signals come in groups; most groups have their own <X>_Timestamp column
  - BMS group has no timestamp of its own -> detected by value change, stamped
    with the row time

Method: for each group keep only rows where that group actually updated
(timestamp advanced / values changed), then zero-order-hold resample every
channel onto one uniform grid. Zero-order hold never invents values between real
samples. A group that stops updating shows up in the staleness report.

Usage:
    python log2motec.py in.csv [out.csv] [--rate 100] [--venue X] [--vehicle X]
"""
import argparse
import array
import csv
import datetime
import math
import os
import struct
import sys

# group name -> (timestamp column or None, [channels])
GROUPS = {
    "T1":     ("T1_Timestamp",     ["Module_A_Temp", "Module_B_Temp", "Module_C_Temp", "Gate_Driver_Temp"]),
    "T2":     ("T2_Timestamp",     ["Control_Board_Temp", "RTD1_Temp", "RTD2_Temp", "Stall_Burst_Temp"]),
    "MotPos": ("MotPos_Timestamp", ["Motor_Angle", "Motor_Speed", "Elec_Frequency", "Delta_Resolver"]),
    "Cur":    ("Cur_Timestamp",    ["Phase_A_Current", "Phase_B_Current", "Phase_C_Current", "DC_Bus_Current"]),
    "Vol":    ("Vol_Timestamp",    ["DC_Bus_Voltage", "Output_Voltage", "VAB_Vd_Voltage", "VBC_Vq_Voltage"]),
    "Torq":   ("Torq_Timestamp",   ["Commanded_Torque", "Torque_Feedback", "Power_On_Timer"]),
    "VN":     ("VN_Timestamp",     ["Yaw", "Pitch", "Roll", "Pos_Ex", "Pos_Ey", "Pos_Ez",
                                    "Vel_Ex", "Vel_Ey", "Vel_Ez", "Accel_X", "Accel_Y", "Accel_Z",
                                    "Gyro_X", "Gyro_Y", "Gyro_Z",
                                    "vx_cog", "vy_cog", "vz_cog", "v_mag_cog",
                                    "ax_cog", "ay_cog", "az_cog", "a_mag_cog"]),
    "BMS":    (None,               ["BMS_Seg0", "BMS_Seg1", "BMS_Seg2", "BMS_Seg3", "BMS_Seg4",
                                    "BMS_TotalV", "BMS_Current", "BMS_LowestCellV", "BMS_LowestIC",
                                    "BMS_LowestIndex", "BMS_PackAvgTemp", "BMS_Latch", "BMS_FaultFlags"]),
}

# Units are INFERRED from the channel names, not from a DBC. Check them.
UNITS = {
    **{c: "C" for c in ["Module_A_Temp", "Module_B_Temp", "Module_C_Temp", "Gate_Driver_Temp",
                        "Control_Board_Temp", "RTD1_Temp", "RTD2_Temp", "Stall_Burst_Temp",
                        "BMS_PackAvgTemp"]},
    "Motor_Angle": "deg", "Motor_Speed": "rpm", "Elec_Frequency": "Hz", "Delta_Resolver": "deg",
    **{c: "A" for c in ["Phase_A_Current", "Phase_B_Current", "Phase_C_Current",
                        "DC_Bus_Current", "BMS_Current"]},
    **{c: "V" for c in ["DC_Bus_Voltage", "Output_Voltage", "VAB_Vd_Voltage", "VBC_Vq_Voltage",
                        "BMS_Seg0", "BMS_Seg1", "BMS_Seg2", "BMS_Seg3", "BMS_Seg4",
                        "BMS_TotalV", "BMS_LowestCellV"]},
    "Commanded_Torque": "Nm", "Torque_Feedback": "Nm", "Power_On_Timer": "",
    "Yaw": "deg", "Pitch": "deg", "Roll": "deg",
    "Pos_Ex": "m", "Pos_Ey": "m", "Pos_Ez": "m",
    "Vel_Ex": "m/s", "Vel_Ey": "m/s", "Vel_Ez": "m/s",
    "Accel_X": "m/s/s", "Accel_Y": "m/s/s", "Accel_Z": "m/s/s",
    "Gyro_X": "rad/s", "Gyro_Y": "rad/s", "Gyro_Z": "rad/s",
    "vx_cog": "m/s", "vy_cog": "m/s", "vz_cog": "m/s", "v_mag_cog": "m/s",
    "ax_cog": "m/s/s", "ay_cog": "m/s/s", "az_cog": "m/s/s", "a_mag_cog": "m/s/s",
}

# Value that means "sensor not present" in this log (Stall_Burst_Temp is always it).
SENTINEL = -1000.0


def load_groups(path):
    """Return (samples, stats, t0, t_end). samples[channel] = [(t_ms, value), ...]."""
    with open(path, newline="") as f:
        rdr = csv.DictReader(f)
        missing = [c for _, (ts, ch) in GROUPS.items() for c in ch + ([ts] if ts else [])
                   if c not in rdr.fieldnames]
        if missing or "Timestamp" not in rdr.fieldnames:
            sys.exit("input is missing expected columns: %s" % (missing or ["Timestamp"]))
        rows = list(rdr)

    t0 = int(float(rows[0]["Timestamp"]))
    t_end = int(float(rows[-1]["Timestamp"]))
    samples = {c: [] for _, ch in GROUPS.values() for c in ch}
    stats = {g: {"updates": 0, "regress": 0, "max_stale_ms": 0} for g in GROUPS}

    for g, (tscol, chans) in GROUPS.items():
        last_ts, last_vals = None, None
        for r in rows:
            row_t = int(float(r["Timestamp"]))
            vals = tuple(float(r[c]) for c in chans)
            if tscol:
                ts = int(float(r[tscol]))
                if ts == 0:
                    continue                          # group not received yet (placeholder zeros)
                stats[g]["max_stale_ms"] = max(stats[g]["max_stale_ms"], row_t - ts)
                if last_ts is not None and ts < last_ts:
                    stats[g]["regress"] += 1          # clock went backwards: ignore sample
                    continue
                if last_ts is not None and ts == last_ts:
                    continue                          # no new data in this group
                last_ts = ts
            else:
                ts = row_t
                if last_vals == vals:
                    continue
                last_vals = vals
            stats[g]["updates"] += 1
            for c, v in zip(chans, vals):
                samples[c].append((ts, v))
    row_times = [int(float(r["Timestamp"])) for r in rows]
    return samples, stats, t0, t_end, row_times


def resample_zoh(series, t0, n, step_ms):
    """Zero-order hold onto grid t0 + i*step_ms. Before the first sample, hold it."""
    out, j = [], 0
    last = series[0][1] if series else 0.0
    for i in range(n):
        t = t0 + i * step_ms
        while j < len(series) and series[j][0] <= t:
            last = series[j][1]
            j += 1
        out.append(last)
    return out


def write_motec_csv(path, channels, units, columns, rate, t0_ms, args):
    n = len(columns[0])
    now = datetime.datetime.now()
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Format", "MoTeC CSV File"])
        w.writerow(["Venue", args.venue])
        w.writerow(["Vehicle", args.vehicle])
        w.writerow(["Driver", args.driver])
        w.writerow(["Device", "log2motec"])
        w.writerow(["Comment", "converted from %s" % os.path.basename(args.input)])
        w.writerow(["Log Date", now.strftime("%d/%m/%Y")])
        w.writerow(["Log Time", now.strftime("%H:%M:%S")])
        w.writerow(["Sample Rate", rate])
        w.writerow(["Duration", "%.3f" % ((n - 1) / rate)])
        w.writerow(["Range", "0", "%.3f" % ((n - 1) / rate)])
        w.writerow([])
        w.writerow(["Time"] + channels)
        w.writerow(["s"] + units)
        for i in range(n):
            w.writerow(["%.3f" % (i / rate)] + [("%.4f" % col[i]).rstrip("0").rstrip(".") or "0"
                                                for col in columns])


# ---- VectorNav position/velocity: ECEF (WGS84) -> lat/lon/alt, local ENU, speed ----
WGS_A = 6378137.0
WGS_F = 1 / 298.257223563
WGS_E2 = WGS_F * (2 - WGS_F)
MIN_ECEF_R = 6.0e6          # |r| below this is a placeholder/no-fix, not a position

# Channels stored as scaled int32 in .ld (value = raw * 10^-dec). float32 would only
# resolve ~0.8 m at 74.8 deg, which makes a visibly jagged track.
LD_INT_DEC = {"GPS Latitude": 7, "GPS Longitude": 7}

DERIVED_UNITS = {
    "GPS Latitude": "deg", "GPS Longitude": "deg", "GPS Altitude": "m",
    "Ground Speed": "km/h", "Pos East": "m", "Pos North": "m", "Pos Up": "m",
    "Odometer": "m",
}


def ecef_to_geodetic(x, y, z):
    """Iterative WGS84 conversion; converges to well under a millimetre in a few steps."""
    lon = math.atan2(y, x)
    p = math.hypot(x, y)
    lat = math.atan2(z, p * (1 - WGS_E2))
    for _ in range(6):
        n = WGS_A / math.sqrt(1 - WGS_E2 * math.sin(lat) ** 2)
        alt = p / math.cos(lat) - n
        lat = math.atan2(z, p * (1 - WGS_E2 * n / (n + alt)))
    n = WGS_A / math.sqrt(1 - WGS_E2 * math.sin(lat) ** 2)
    alt = p / math.cos(lat) - n
    return math.degrees(lat), math.degrees(lon), alt


def derive_position(samples):
    """Build GPS/ENU/speed channels from Pos_E*/Vel_E* (VectorNav ECEF) samples.
    Returns ({name: [(t_ms, value)]}, report string or None)."""
    px, py, pz = samples["Pos_Ex"], samples["Pos_Ey"], samples["Pos_Ez"]
    vx, vy, vz = samples["Vel_Ex"], samples["Vel_Ey"], samples["Vel_Ez"]
    out = {k: [] for k in DERIVED_UNITS}
    ref = None
    odo, last_t = 0.0, None
    for i in range(min(len(px), len(vx))):
        t = px[i][0]
        x, y, z = px[i][1], py[i][1], pz[i][1]
        if math.sqrt(x * x + y * y + z * z) < MIN_ECEF_R:
            continue
        lat, lon, alt = ecef_to_geodetic(x, y, z)
        if ref is None:
            ref = (x, y, z, math.radians(lat), math.radians(lon), alt)
        dx, dy, dz = x - ref[0], y - ref[1], z - ref[2]
        sp, cp, sl, cl = math.sin(ref[3]), math.cos(ref[3]), math.sin(ref[4]), math.cos(ref[4])
        speed = math.sqrt(vx[i][1] ** 2 + vy[i][1] ** 2 + vz[i][1] ** 2)   # m/s, frame independent
        if last_t is not None:
            odo += speed * (t - last_t) / 1000.0
        last_t = t
        for name, val in (("GPS Latitude", lat), ("GPS Longitude", lon), ("GPS Altitude", alt),
                          ("Ground Speed", speed * 3.6),
                          ("Pos East", -sl * dx + cl * dy),
                          ("Pos North", -sp * cl * dx - sp * sl * dy + cp * dz),
                          ("Pos Up", cp * cl * dx + cp * sl * dy + sp * dz),
                          ("Odometer", odo)):
            out[name].append((t, val))
    if ref is None:
        return {}, None
    return out, "reference fix %.6f N %.6f E, alt %.1f m" % (math.degrees(ref[3]), math.degrees(ref[4]), ref[5])


LD_TEMPLATE = r"D:\MoTeC\Logged Data\Samples\Circuit\Sample.ld"
LD_CHAN_FMT = "<IIIIH HHH hhhh 32s 8s 12s 40x"      # 124 bytes, validated on Sample.ld
LD_CHAN_SIZE = struct.calcsize(LD_CHAN_FMT)


def write_ld(path, channels, units, columns, rate, args):
    """Native MoTeC .ld. The header/event/venue/vehicle scaffolding is copied from
    a real i2 sample log (--ld-template) and its text fields patched, so only the
    layout I verified against that sample is being reproduced. Channels are float32
    (dtype 0x07, size 4) with identity scaling, at one fixed rate."""
    tpl = open(args.ld_template, "rb").read()
    meta_ptr, = struct.unpack_from("<I", tpl, 8)
    ev_ptr, = struct.unpack_from("<I", tpl, 0x24)
    hdr = bytearray(tpl[:meta_ptr])
    ven_ptr, = struct.unpack_from("<H", hdr, ev_ptr + 64 + 64 + 1024)
    veh_ptr, = struct.unpack_from("<H", hdr, ven_ptr + 64 + 1034)
    assert 0 < ven_ptr < veh_ptr < meta_ptr, "template layout not as expected"

    def put(off, text, size):
        b = text.encode("ascii", "replace")[:size - 1]
        hdr[off:off + size] = b.ljust(size, b"\0")

    now = datetime.datetime.now()
    put(0x5E, now.strftime("%d/%m/%Y"), 16)
    put(0x7E, now.strftime("%H:%M:%S"), 16)
    put(0x9E, args.driver, 64)
    put(0xDE, args.vehicle, 64)
    put(0x15E, args.venue, 64)
    put(0x624, "converted from " + os.path.basename(args.input), 64)
    put(ev_ptr, os.path.splitext(os.path.basename(args.input))[0], 64)
    put(ev_ptr + 64, "", 64)
    put(ev_ptr + 128, "log2motec", 1024)
    put(ven_ptr, args.venue, 64)
    put(veh_ptr, args.vehicle, 64)
    hdr[veh_ptr + 64:veh_ptr + 64 + 128 + 4 + 32 + 32] = bytes(128 + 4 + 32 + 32)

    N = len(channels)
    data_ptr = meta_ptr + LD_CHAN_SIZE * N
    struct.pack_into("<I", hdr, 12, data_ptr)
    struct.pack_into("<I", hdr, 0x56, N)

    recs, blobs, off = bytearray(), [], data_ptr
    for i, (name, unit, col) in enumerate(zip(channels, units, columns)):
        prev = meta_ptr + LD_CHAN_SIZE * (i - 1) if i else 0
        nxt = meta_ptr + LD_CHAN_SIZE * (i + 1) if i < N - 1 else 0
        dec = LD_INT_DEC.get(name)
        if dec is None:
            dtype, blob = 0x07, array.array("f", col)           # float32, identity scaling
            dec = 0
        else:
            dtype, blob = 0x03, array.array("i", [round(v * 10 ** dec) for v in col])
        recs += struct.pack(LD_CHAN_FMT, prev, nxt, off, len(col), i + 1,
                            dtype, 4, rate, 0, 1, 1, dec,
                            name.encode("ascii", "replace")[:31],
                            name.encode("ascii", "replace")[:7],
                            unit.encode("ascii", "replace")[:11])
        if sys.byteorder != "little":
            blob.byteswap()
        blobs.append(blob.tobytes())
        off += len(blobs[-1])
    with open(path, "wb") as f:
        f.write(hdr)
        f.write(recs)
        for b in blobs:
            f.write(b)


def read_ld_summary(path, show=4):
    """Re-read a .ld with the same layout and print what i2 would see."""
    d = open(path, "rb").read()
    meta, data = struct.unpack_from("<II", d, 8)
    nch, = struct.unpack_from("<I", d, 0x56)
    p, k = meta, 0
    print("  re-read %s: %d bytes, %d channels declared" % (os.path.basename(path), len(d), nch))
    while p and k < nch + 1:
        (prev, nxt, dptr, cnt, _, dt, dsz, fq, sh, mu, sc, dc,
         nm, _short, un) = struct.unpack_from(LD_CHAN_FMT, d, p)
        m = min(cnt, 3)
        if dt == 0x03:
            vals = [v * 10.0 ** -dc for v in struct.unpack_from("<%di" % m, d, dptr + (cnt // 2) * 4)]
        else:
            vals = struct.unpack_from("<%df" % m, d, dptr + (cnt // 2) * 4)
        if k < show or nxt == 0 or nm.startswith(b"GPS") or nm.startswith(b"Ground"):
            print("    %-22s %-6s %4d Hz x %d  first %s" % (
                nm.rstrip(b"\0").decode(), un.rstrip(b"\0").decode(), fq, cnt,
                [round(v, 3) for v in vals]))
        assert dptr + cnt * 4 <= len(d), "channel data past end of file"
        p, k = nxt, k + 1
    assert k == nch, "channel list length %d != header %d" % (k, nch)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input")
    ap.add_argument("output", nargs="?")
    ap.add_argument("--rate", type=int, default=100, help="output sample rate in Hz (default 100)")
    ap.add_argument("--max-hold", type=int, default=2500,
                    help="ms of no logged rows before Log_Valid drops to 0 (default 2500; "
                         "can_data23 logs in bursts ~every 0.5-2 s, p95 gap = 2.3 s)")
    ap.add_argument("--ld-template", default=LD_TEMPLATE,
                    help="an i2 sample .ld used for header scaffolding (output ending in .ld)")
    ap.add_argument("--venue", default="")
    ap.add_argument("--vehicle", default="Formula Manipal")
    ap.add_argument("--driver", default="")
    args = ap.parse_args()
    out = args.output or os.path.splitext(args.input)[0] + "_motec.csv"

    samples, stats, t0, t_end, row_times = load_groups(args.input)
    step_ms = 1000.0 / args.rate
    n = int((t_end - t0) / step_ms) + 1

    channels, units, columns, dropped = [], [], [], []
    for g, (_, chans) in GROUPS.items():
        for c in chans:
            vals = [v for _, v in samples[c]]
            if vals and all(v == SENTINEL for v in vals):
                dropped.append(c)                     # sensor never present
                continue
            channels.append(c)
            units.append(UNITS.get(c, ""))
            columns.append(resample_zoh(samples[c], t0, n, step_ms))

    # VectorNav ECEF position/velocity -> GPS lat/lon/alt, ground speed, local ENU.
    derived, ref_note = derive_position(samples)
    for name, series in derived.items():
        if series:
            channels.append(name)
            units.append(DERIVED_UNITS[name])
            columns.append(resample_zoh(series, t0, n, step_ms))
    if ref_note:
        print("  position: %d fixes, %s" % (len(derived["GPS Latitude"]), ref_note))

    # Zero-order hold keeps the last value flat across logging gaps, which would look
    # like real data. Log_Age_ms = time since the last logged row; Log_Valid = 1 only
    # while that is <= --max-hold. Filter or math on Log_Valid in i2 to ignore gaps.
    last_row = resample_zoh([(t, float(t)) for t in row_times], t0, n, step_ms)
    age = [max(0.0, t0 + i * step_ms - last_row[i]) for i in range(n)]
    channels += ["Log_Age_ms", "Log_Valid"]
    units += ["ms", ""]
    columns += [age, [1.0 if a <= args.max_hold else 0.0 for a in age]]
    gap_s = sum(1 for a in age if a > args.max_hold) / args.rate

    if out.lower().endswith(".ld"):
        write_ld(out, channels, units, columns, args.rate, args)
    else:
        write_motec_csv(out, channels, units, columns, args.rate, t0, args)

    print("wrote %s" % out)
    if out.lower().endswith(".ld"):
        read_ld_summary(out)
    print("  %d channels, %d samples @ %d Hz = %.1f s" % (len(channels), n, args.rate, (n - 1) / args.rate))
    print("  %.1f s of %.1f s is gap (no logged row for > %d ms): flagged by Log_Valid = 0"
          % (gap_s, (n - 1) / args.rate, args.max_hold))
    if dropped:
        print("  dropped (always %.0f = sensor absent): %s" % (SENTINEL, ", ".join(dropped)))
    print("  group update counts / worst staleness (row time - group time):")
    for g, s in stats.items():
        print("    %-7s updates %4d  max stale %6d ms  clock regressions %d"
              % (g, s["updates"], s["max_stale_ms"], s["regress"]))


if __name__ == "__main__":
    main()
