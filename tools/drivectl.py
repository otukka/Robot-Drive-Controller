#!/usr/bin/env python3
"""drivectl: reference UDP client for the drive-controller protocol.

Sends DRIVE, STOP, PING, ESTOP and RESET to the controller and prints the
FEEDBACK and PONG it gets back. Standard library only. The protocol is
docs/protocol.md; usage is docs/drivectl.md.

    drivectl.py ping [--count N]
    drivectl.py drive SPEED_MM_S STEERING_MRAD [--rate HZ] [--duration S] [--reset]
    drivectl.py stop [--rate HZ] [--duration S]
    drivectl.py estop
    drivectl.py reset

The host comes from --host, $DRIVE_HOST, or the host part of $DRIVE_BOARD.
"""

import argparse
import dataclasses
import json
import os
import select
import signal
import socket
import struct
import sys
import threading
import time

# --- Codec (docs/protocol.md) -------------------------------------------------

MAGIC = b"RD"
VERSION = 1
DEFAULT_PORT = 5005

DRIVE = 0x01
STOP = 0x02
PING = 0x03
ESTOP = 0x04
RESET = 0x05
FEEDBACK = 0x81
PONG = 0x82

TYPE_NAMES = {
    DRIVE: "DRIVE",
    STOP: "STOP",
    PING: "PING",
    ESTOP: "ESTOP",
    RESET: "RESET",
    FEEDBACK: "FEEDBACK",
    PONG: "PONG",
}

HEADER = struct.Struct("<2sBBH")  # magic, version, type, seq
PAYLOADS = {
    DRIVE: struct.Struct("<hh"),  # speed_mm_s, steering_mrad
    STOP: struct.Struct("<"),
    PING: struct.Struct("<"),
    ESTOP: struct.Struct("<"),
    RESET: struct.Struct("<H"),  # lockout_id
    # timestamp_ms, encoder_left, encoder_right, speed_left_mm_s,
    # speed_right_mm_s, supply_mv, status, lockout_id, last_rx_seq
    FEEDBACK: struct.Struct("<IiihhHHHH"),
    PONG: struct.Struct("<HIHH"),  # ping_seq, timestamp_ms, status, lockout_id
}

STATUS_FLAGS = (
    # Lockout reasons (low byte)
    (0x0001, "TIMEOUT"),
    (0x0002, "NO_MOTOR_POWER"),
    (0x0004, "MOTOR_DRIVER_ERROR"),
    (0x0008, "SERVO_ERROR"),
    (0x0010, "ESTOP"),
    (0x0020, "STARTUP"),
    # State (high byte)
    (0x0100, "SAFE_STATE"),
    (0x0200, "LIMITED"),
)
LOCKOUT_REASONS = 0x003F
FLAG_ESTOP = 0x0010

INT16_MIN, INT16_MAX = -(1 << 15), (1 << 15) - 1


@dataclasses.dataclass(frozen=True)
class Drive:
    seq: int
    speed_mm_s: int
    steering_mrad: int


@dataclasses.dataclass(frozen=True)
class Stop:
    seq: int


@dataclasses.dataclass(frozen=True)
class Ping:
    seq: int


@dataclasses.dataclass(frozen=True)
class Estop:
    seq: int


@dataclasses.dataclass(frozen=True)
class Reset:
    seq: int
    lockout_id: int


@dataclasses.dataclass(frozen=True)
class Feedback:
    seq: int
    timestamp_ms: int
    encoder_left: int
    encoder_right: int
    speed_left_mm_s: int
    speed_right_mm_s: int
    supply_mv: int
    status: int
    lockout_id: int
    last_rx_seq: int


@dataclasses.dataclass(frozen=True)
class Pong:
    seq: int
    ping_seq: int
    timestamp_ms: int
    status: int
    lockout_id: int


_TYPE_OF = {
    Drive: DRIVE,
    Stop: STOP,
    Ping: PING,
    Estop: ESTOP,
    Reset: RESET,
    Feedback: FEEDBACK,
    Pong: PONG,
}
_FROM_PC = (Drive, Stop, Ping, Estop, Reset)
_CLASS_OF = {code: cls for cls, code in _TYPE_OF.items()}


class ProtocolError(ValueError):
    """A datagram that isn't a valid message.

    reason matches the C++ DecodeStatus: "too_short", "bad_magic",
    "bad_version", "unknown_type" or "bad_length".
    """

    def __init__(self, reason, detail=""):
        super().__init__(f"{reason}: {detail}" if detail else reason)
        self.reason = reason


def message_size(msg_type):
    """Size of a whole message of this type, or 0 for an unknown type."""
    payload = PAYLOADS.get(msg_type)
    return HEADER.size + payload.size if payload else 0


def encode(msg):
    """Encodes one of the message dataclasses to bytes."""
    msg_type = _TYPE_OF[type(msg)]
    fields = dataclasses.astuple(msg)
    return HEADER.pack(MAGIC, VERSION, msg_type, fields[0] & 0xFFFF) + PAYLOADS[msg_type].pack(
        *fields[1:]
    )


def decode(data):
    """Decodes one datagram. Raises ProtocolError, with checks in the same order
    as the C++ decoder."""
    if len(data) < HEADER.size:
        raise ProtocolError("too_short", f"{len(data)} bytes")
    magic, version, msg_type, seq = HEADER.unpack_from(data)
    if magic != MAGIC:
        raise ProtocolError("bad_magic", repr(magic))
    if version != VERSION:
        raise ProtocolError("bad_version", str(version))
    if msg_type not in PAYLOADS:
        raise ProtocolError("unknown_type", f"0x{msg_type:02x}")
    if len(data) != message_size(msg_type):
        raise ProtocolError("bad_length", f"{len(data)} bytes for {TYPE_NAMES[msg_type]}")
    return _CLASS_OF[msg_type](seq, *PAYLOADS[msg_type].unpack_from(data, HEADER.size))


def flag_names(status):
    """Names of the set status flags. Reserved bits show as hex."""
    names = [name for bit, name in STATUS_FLAGS if status & bit]
    unknown = status & ~sum(bit for bit, _ in STATUS_FLAGS) & 0xFFFF
    if unknown:
        names.append(f"0x{unknown:04x}")
    return names


def is_locked_out(status):
    """True if any lockout reason is set: the controller ignores DRIVE until a
    RESET clears them."""
    return bool(status & LOCKOUT_REASONS)


def seq_newer(seq, last):
    """True if seq comes after last in 16-bit serial-number order."""
    distance = (seq - last) & 0xFFFF
    return 0 < distance < 0x8000


def seq_lost(prev, seq):
    """Packets missing between two received seqs (0 if seq follows prev, or
    if seq is not newer)."""
    distance = (seq - prev) & 0xFFFF
    return distance - 1 if 0 < distance < 0x8000 else 0


# --- Client -------------------------------------------------------------------


class Client:
    """A UDP socket connected to the controller, with the PC's seq counter and
    receive statistics."""

    def __init__(self, host, port=DEFAULT_PORT, seq_start=0):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        # connect() makes the kernel drop datagrams from any other address.
        self.sock.connect((host, port))
        self.seq = seq_start & 0xFFFF
        self.sent = 0
        self.received = 0
        self.lost = 0  # controller → PC packets missing from the seq stream
        self.bad = 0  # datagrams that failed to decode
        self.refused = 0  # ICMP port unreachable: nothing listening
        self.last_rx_seq = None
        self.ping_times = {}  # PING seq → monotonic send time

    def close(self):
        self.sock.close()

    def fileno(self):
        return self.sock.fileno()

    def _send(self, msg):
        try:
            self.sock.send(encode(msg))
        except ConnectionRefusedError:
            self.refused += 1
        self.sent += 1
        self.seq = (self.seq + 1) & 0xFFFF
        return msg.seq

    def send_drive(self, speed_mm_s, steering_mrad):
        return self._send(Drive(self.seq, speed_mm_s, steering_mrad))

    def send_stop(self):
        return self._send(Stop(self.seq))

    def send_ping(self):
        seq = self.seq
        self.ping_times[seq] = time.monotonic()
        return self._send(Ping(seq))

    def send_estop(self):
        return self._send(Estop(self.seq))

    def send_reset(self, lockout_id):
        return self._send(Reset(self.seq, lockout_id & 0xFFFF))

    def receive(self, timeout):
        """Waits up to timeout seconds for one datagram. Returns the decoded
        message, or None on timeout or an undecodable datagram."""
        ready, _, _ = select.select([self.sock], [], [], max(0.0, timeout))
        if not ready:
            return None
        try:
            data = self.sock.recv(2048)
        except ConnectionRefusedError:
            self.refused += 1
            return None
        try:
            msg = decode(data)
        except ProtocolError:
            self.bad += 1
            return None
        if isinstance(msg, _FROM_PC):
            self.bad += 1  # wrong direction
            return None
        self.received += 1
        if self.last_rx_seq is not None:
            self.lost += seq_lost(self.last_rx_seq, msg.seq)
        if self.last_rx_seq is None or seq_newer(msg.seq, self.last_rx_seq):
            self.last_rx_seq = msg.seq
        return msg

    def rtt_ms(self, pong):
        """Round-trip time of a PONG in ms, or None if its PING is unknown."""
        sent = self.ping_times.pop(pong.ping_seq, None)
        return None if sent is None else (time.monotonic() - sent) * 1000.0


# --- Output -------------------------------------------------------------------


class Printer:
    def __init__(self, json_lines=False, show_feedback=True, out=None):
        self.json = json_lines
        self.show_feedback = show_feedback
        self.out = out or sys.stdout
        self.last_status = None  # (status, lockout_id) from the latest FEEDBACK or PONG
        self.pongs = 0
        self.rtts = []

    def _emit(self, record, text):
        if self.json:
            print(json.dumps(record), file=self.out, flush=True)
        else:
            print(text, file=self.out, flush=True)

    def message(self, client, msg):
        if isinstance(msg, (Feedback, Pong)):
            self.last_status = (msg.status, msg.lockout_id)
        if isinstance(msg, Feedback):
            if not self.show_feedback:
                return
            flags = flag_names(msg.status)
            record = dict(dataclasses.asdict(msg), type="feedback", flags=flags)
            text = (
                f"FEEDBACK seq={msg.seq} t={msg.timestamp_ms}ms "
                f"enc={msg.encoder_left}/{msg.encoder_right} "
                f"speed={msg.speed_left_mm_s}/{msg.speed_right_mm_s}mm/s "
                f"supply={msg.supply_mv}mV last_rx_seq={msg.last_rx_seq} "
                f"lockout_id={msg.lockout_id} flags={','.join(flags) or '-'}"
            )
            self._emit(record, text)
        elif isinstance(msg, Pong):
            self.pongs += 1
            rtt = client.rtt_ms(msg)
            if rtt is not None:
                self.rtts.append(rtt)
            flags = flag_names(msg.status)
            record = dict(dataclasses.asdict(msg), type="pong", rtt_ms=rtt, flags=flags)
            rtt_text = "?" if rtt is None else f"{rtt:.1f}ms"
            text = (
                f"PONG seq={msg.seq} ping_seq={msg.ping_seq} t={msg.timestamp_ms}ms "
                f"rtt={rtt_text} lockout_id={msg.lockout_id} flags={','.join(flags) or '-'}"
            )
            self._emit(record, text)

    def event(self, kind, text, **fields):
        """A line about something drivectl did (reset, estop)."""
        self._emit(dict(fields, type=kind), f"drivectl: {text}")

    def summary(self, client):
        record = {
            "type": "summary",
            "sent": client.sent,
            "received": client.received,
            "lost": client.lost,
            "bad": client.bad,
            "pongs": self.pongs,
        }
        if self.rtts:
            record["rtt_ms"] = {
                "min": min(self.rtts),
                "avg": sum(self.rtts) / len(self.rtts),
                "max": max(self.rtts),
            }
        if self.last_status is not None:
            record["last_flags"] = flag_names(self.last_status[0])
            record["lockout_id"] = self.last_status[1]
        if self.json:
            print(json.dumps(record), file=self.out, flush=True)
            return
        parts = [f"sent {client.sent}", f"received {client.received}", f"lost {client.lost}"]
        if client.bad:
            parts.append(f"bad {client.bad}")
        if self.rtts:
            r = record["rtt_ms"]
            parts.append(f"rtt min/avg/max {r['min']:.1f}/{r['avg']:.1f}/{r['max']:.1f} ms")
        if self.last_status is not None:
            parts.append("last flags " + (",".join(record["last_flags"]) or "-"))
        print("drivectl: " + ", ".join(parts), file=sys.stderr)
        if self.last_status is not None and is_locked_out(self.last_status[0]):
            print(
                "drivectl: the controller is locked out and ignores DRIVE; "
                "clear it with 'reset' or 'drive --reset'",
                file=sys.stderr,
            )
        if client.refused:
            print("drivectl: port unreachable (is the controller running?)", file=sys.stderr)


# --- Commands -----------------------------------------------------------------


def pump(client, printer, until):
    """Receives and prints messages until the monotonic time `until`."""
    while True:
        remaining = until - time.monotonic()
        if remaining <= 0:
            return
        msg = client.receive(remaining)
        if msg is not None:
            printer.message(client, msg)


def stream(client, printer, send, rate, duration):
    """Calls send() at `rate` Hz for `duration` seconds (at least once), and
    prints what comes back in between. Sends are scheduled on a fixed grid,
    so a slow receive doesn't make the rate drift."""
    period = 1.0 / rate
    start = time.monotonic()
    count = max(1, round(duration * rate))
    for i in range(count):
        pump(client, printer, start + i * period)
        send()
    pump(client, printer, start + count * period)


def wait_for(client, printer, match, timeout):
    """Receives and prints messages for up to timeout seconds, and returns the
    first one for which match(msg) is true, or None."""
    until = time.monotonic() + timeout
    while True:
        remaining = until - time.monotonic()
        if remaining <= 0:
            return None
        msg = client.receive(remaining)
        if msg is None:
            continue
        printer.message(client, msg)
        if match(msg):
            return msg


STOP_BURST = 3  # STOPs sent after a drive stream, one period apart
ESTOP_BURST = 3  # ESTOPs sent by the estop command
REPLY_TIMEOUT = 0.5  # seconds to wait for a PONG or a FEEDBACK reply
RESET_ATTEMPTS = 3


def clear_lockout(client, printer):
    """Clears the controller's lockout: PING for the current lockout_id, RESET with
    it, and wait for the FEEDBACK reply. Returns True when the controller
    reports no lockout reason."""
    for _ in range(RESET_ATTEMPTS):
        client.send_ping()
        pong = wait_for(client, printer, lambda m: isinstance(m, Pong), REPLY_TIMEOUT)
        if pong is None:
            continue
        if not is_locked_out(pong.status):
            printer.event("reset", "not locked out", ok=True, lockout_id=pong.lockout_id, flags=[])
            return True
        client.send_reset(pong.lockout_id)
        # The controller answers RESET with a FEEDBACK. Periodic FEEDBACK may
        # come first, so wait for one that shows the result: not locked out, or a
        # different lockout_id (a new lockout event: start over).
        reply = wait_for(
            client,
            printer,
            lambda m: isinstance(m, Feedback)
            and (not is_locked_out(m.status) or m.lockout_id != pong.lockout_id),
            REPLY_TIMEOUT,
        )
        if reply is not None and not is_locked_out(reply.status):
            printer.event("reset", "lockout cleared", ok=True,
                          lockout_id=reply.lockout_id, flags=[])
            return True
    status, lockout_id = printer.last_status or (0, 0)
    reasons = flag_names(status & LOCKOUT_REASONS)
    if printer.last_status is None:
        text = "reset failed: no reply from the controller"
    else:
        text = "reset failed, still locked out: " + (",".join(reasons) or "-")
    printer.event("reset", text, ok=False, lockout_id=lockout_id, flags=reasons)
    return False


def cmd_reset(client, printer, args):
    return 0 if clear_lockout(client, printer) else 1


def cmd_estop(client, printer, args):
    for _ in range(ESTOP_BURST):
        client.send_estop()
    # The controller answers every ESTOP with a FEEDBACK.
    reply = wait_for(
        client,
        printer,
        lambda m: isinstance(m, Feedback) and m.status & FLAG_ESTOP,
        REPLY_TIMEOUT,
    )
    if reply is None:
        printer.event("estop", "ESTOP not confirmed: no reply", ok=False)
        return 1
    text = f"ESTOP: locked out, lockout_id {reply.lockout_id}"
    printer.event("estop", text, ok=True, lockout_id=reply.lockout_id)
    return 0


def cmd_drive(client, printer, args):
    if args.reset and not clear_lockout(client, printer):
        return 1
    stream(
        client,
        printer,
        lambda: client.send_drive(args.speed, args.steering),
        args.rate,
        args.duration,
    )
    if not args.no_stop:
        stream(client, printer, client.send_stop, args.rate, STOP_BURST / args.rate)
    return 0


def cmd_stop(client, printer, args):
    stream(client, printer, client.send_stop, args.rate, args.duration)
    return 0


def cmd_ping(client, printer, args):
    stream(client, printer, client.send_ping, args.rate, args.count / args.rate)
    # Give the last PONG time to arrive.
    pump(client, printer, time.monotonic() + args.wait)
    return 0 if printer.pongs > 0 else 1


# --- CLI ----------------------------------------------------------------------


def default_host():
    host = os.environ.get("DRIVE_HOST")
    if host:
        return host
    board = os.environ.get("DRIVE_BOARD", "")
    return board.rsplit("@", 1)[-1] or None


def int16(text):
    value = int(text, 0)
    if not INT16_MIN <= value <= INT16_MAX:
        raise argparse.ArgumentTypeError(f"{value} is outside int16 ({INT16_MIN}..{INT16_MAX})")
    return value


def positive_float(text):
    value = float(text)
    if value <= 0:
        raise argparse.ArgumentTypeError(f"must be > 0, got {text}")
    return value


def non_negative_float(text):
    value = float(text)
    if value < 0:
        raise argparse.ArgumentTypeError(f"must be >= 0, got {text}")
    return value


def build_parser():
    parser = argparse.ArgumentParser(
        prog="drivectl.py",
        description="Reference UDP client for the drive-controller protocol (docs/protocol.md).",
    )
    parser.add_argument(
        "--host",
        default=default_host(),
        help="controller address (default: $DRIVE_HOST, or the host part of $DRIVE_BOARD)",
    )
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help="UDP port (default 5005)")
    parser.add_argument(
        "--json", action="store_true", help="print one JSON object per line, summary last"
    )
    parser.add_argument("-q", "--quiet", action="store_true", help="don't print FEEDBACK")
    parser.add_argument(
        "--seq-start", type=lambda s: int(s, 0), default=0, help="first seq to send (default 0)"
    )
    sub = parser.add_subparsers(dest="command", required=True)

    drive = sub.add_parser("drive", help="stream DRIVE, then send STOP")
    drive.add_argument("speed", type=int16, metavar="SPEED_MM_S", help="speed, mm/s, + forward")
    drive.add_argument(
        "steering", type=int16, metavar="STEERING_MRAD", help="steering angle, mrad, + left"
    )
    drive.add_argument("--rate", type=positive_float, default=20.0, help="Hz (default 20)")
    drive.add_argument(
        "--duration", type=non_negative_float, default=1.0, help="seconds (default 1)"
    )
    drive.add_argument(
        "--reset",
        action="store_true",
        help="clear the controller's lockout first (see 'reset'); give up if it stays locked out",
    )
    drive.add_argument(
        "--no-stop",
        action="store_true",
        help="don't send STOP at the end, so the controller's timeout stops the robot "
        "(Ctrl-C and SIGTERM still send STOP)",
    )
    drive.set_defaults(func=cmd_drive)

    stop = sub.add_parser("stop", help="send STOP; with --duration, stream it and print feedback")
    stop.add_argument("--rate", type=positive_float, default=20.0, help="Hz (default 20)")
    stop.add_argument(
        "--duration",
        type=non_negative_float,
        default=STOP_BURST / 20.0,
        help="seconds (default 0.15: 3 packets at 20 Hz)",
    )
    stop.set_defaults(func=cmd_stop)

    ping = sub.add_parser("ping", help="send PING and print PONG round-trip times")
    ping.add_argument("-c", "--count", type=int, default=4, help="number of PINGs (default 4)")
    ping.add_argument("--rate", type=positive_float, default=1.0, help="Hz (default 1)")
    ping.add_argument(
        "--wait", type=non_negative_float, default=1.0, help="seconds to wait for the last PONG"
    )
    ping.set_defaults(func=cmd_ping)

    estop = sub.add_parser(
        "estop", help="send ESTOP: lock out in the safe state until a RESET (works from any client)"
    )
    estop.set_defaults(func=cmd_estop)

    reset = sub.add_parser(
        "reset", help="clear the controller's lockout (ESTOP, timeout, fault, startup)"
    )
    reset.set_defaults(func=cmd_reset)

    return parser


class Terminated(Exception):
    pass


def _on_sigterm(signum, frame):
    raise Terminated()


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    if not args.host:
        parser.error("no controller address: pass --host or set DRIVE_HOST")
    if args.command == "ping" and args.count < 1:
        parser.error("--count must be at least 1")

    client = Client(args.host, args.port, args.seq_start)
    # These print only their replies, not the FEEDBACK stream.
    show_feedback = not args.quiet and args.command not in ("ping", "estop", "reset")
    printer = Printer(json_lines=args.json, show_feedback=show_feedback)
    previous = None
    # signal.signal() only works in the main thread (tests call main() from
    # others).
    if threading.current_thread() is threading.main_thread():
        previous = signal.signal(signal.SIGTERM, _on_sigterm)
    try:
        status = args.func(client, printer, args)
    except (KeyboardInterrupt, Terminated):
        # Leave the robot stopped after drive or stop. The other commands
        # never drive.
        if args.command in ("drive", "stop"):
            for _ in range(STOP_BURST):
                client.send_stop()
        status = 130
    finally:
        if previous is not None:
            signal.signal(signal.SIGTERM, previous)
    printer.summary(client)
    client.close()
    return status


if __name__ == "__main__":
    sys.exit(main())
