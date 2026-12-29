"""A processor that is two machines, a main and its backup, driven from outside
the process (namespace draft §208, docs/godot-authoring-protocol-0.1.md §3.1).

THIS FILE IS BOTH PROCESSORS, each a UDP socket as in authoring.py. A pair is
two computers, and Go.dot tells them apart by their addresses: so the main
speaks to Go.dot over the loopback address and the backup over this machine's
own address on its network, which is the one way one machine has two. On a
machine with no network address beside the loopback there is no pair to make,
and the walk says so and passes.

What it walks: the main declares and says it is one of two, which gives the
device its second host; a cue fired is heard at BOTH sockets; the show is
locked; the backup declares from the second host, which is answered `updated`
with nothing of the show moved, and from then on it is the backup that leads
- `mount/leader` says so, the answer to a capture goes to it, and the cue
still reaches both; the main declares again and leads again; and `wfg replay`
of the session's log makes the same show.
"""
import socket
import sys
import tempfile
import time
from pathlib import Path

import common

SHOW = ('<Show><Lists goDebounce="0"><List id="7K2QM9X4" name="Cues"/></Lists><Mounts/><Network/></Show>')
LIST = "7K2QM9X4"


def own_address() -> str:
    """This machine's address on its network, or empty: the one a datagram to
    somewhere else would leave from. Nothing is sent to find it."""
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        probe.connect(("192.0.2.1", 9))
        address = probe.getsockname()[0]
    except OSError:
        return ""
    finally:
        probe.close()
    return "" if address.startswith("127.") or address == "0.0.0.0" else address


def run(locale: str) -> int:
    report = common.Report(f"a processor that is two machines ({locale})")
    network = own_address()

    if not network:
        print("authoring_pair: no network address beside the loopback on this machine; a pair needs two. Not run.")
        return report.finish()

    main = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    main.bind(("127.0.0.1", 0))
    main.settimeout(3.0)
    main_port = main.getsockname()[1]

    backup = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    backup.bind((network, 0))
    backup.settimeout(3.0)
    backup_port = backup.getsockname()[1]

    def receive(at, address, tries=20):
        """The next datagram at `address` on that socket, its arguments."""
        for _ in range(tries):
            try:
                data, _ = at.recvfrom(65536)
            except socket.timeout:
                return None
            decoded = common.osc_decode(data)
            if decoded and decoded[0] == address:
                return decoded[1]
        return None

    def quiet(at, address, seconds=0.4):
        """Whether nothing at `address` arrives on that socket for a moment."""
        at.settimeout(seconds)
        try:
            return receive(at, address, tries=5) is None
        finally:
            at.settimeout(3.0)

    with tempfile.TemporaryDirectory(prefix="wfg-authoring-pair-") as scratch:
        room = Path(scratch)
        bundle = room / "Paired"
        bundle.mkdir()
        (bundle / "Paired.wfg").write_text('<Bundle formatVersion="1"/>', encoding="utf-8")
        (bundle / "show.xml").write_text(SHOW, encoding="utf-8")
        log = room / "session.wfglog"
        replayed = room / "replayed"

        with common.Server(bundle, log=log, locale=locale) as server:
            def from_main(address, args):
                main.sendto(common.osc_encode(address, args), ("127.0.0.1", server.osc_port))

            def from_backup(address, args):
                backup.sendto(common.osc_encode(address, args), (network, server.osc_port))

            def read(address):
                reply = common.wait_until(lambda: common.http_json(server.http_port, address))
                values = (reply or {}).get("VALUE", [])
                if not values:
                    return ""
                if isinstance(values[0], bool):
                    return "true" if values[0] else "false"
                return str(values[0])

            def settled(address, wanted):
                common.wait_until(lambda: read(address) == wanted)
                return read(address)

            # --- the main declares, and says it is one of two -------------------
            from_main("/godot/cmd/mount/declare", ["/proc", main_port, 0, "Processor"])
            declared = receive(main, "/godot/declared")
            report.check(declared is not None and declared[1] == "created", "the main's declare is answered `created`",
                         repr(declared))
            device = declared[0] if declared else ""
            base = f"/godot/mount/{device}"

            from_main("/godot/cmd/mount/pair", ["/proc", "main", network, backup_port, 0])
            paired = receive(main, "/godot/paired")
            report.equal(paired, [device, "updated"], "saying it is one of two is answered `updated`, at the main")
            report.equal(settled(f"{base}/secondHost", network), network, "the device has the backup as its second host")
            report.equal(settled(f"{base}/secondPort", str(backup_port)), str(backup_port), "at the port the main named")
            report.equal(read(f"{base}/host"), "127.0.0.1", "and the main is still its first")
            report.equal(settled(f"{base}/leader", f"127.0.0.1:{main_port}"), f"127.0.0.1:{main_port}",
                         "the main leads: it is the one that declared")

            # --- a cue, fired: both machines hear it ------------------------------
            from_main("/godot/cmd/cue/capture", ["/proc", "list", "", "", "Snap", "", "", "", "/proc/x", "i:3"])
            captured = receive(main, "/godot/captured")
            report.check(captured is not None and captured[1] == "created", "a capture from the main is answered at the main",
                         repr(captured))
            cue = captured[0] if captured else ""

            from_main("/godot/cmd/cue/fire", [cue])
            report.equal(receive(main, "/proc/x"), [3], "the cue's message reaches the main")
            report.equal(receive(backup, "/proc/x"), [3], "and the backup, which hears what its main does")

            # --- the show is locked, and the backup takes over --------------------
            from_main("/godot/cmd/node/set", ["/godot/document/locked", "true"])
            report.check(common.wait_until(lambda: read("/godot/document/locked") == "true") is not None, "the show is locked")
            errors_before = read("/godot/engine/errorCount")

            from_backup("/godot/cmd/mount/declare", ["/proc", backup_port, 0, "Processor"])
            taken = receive(backup, "/godot/declared")
            report.equal(taken, [device, "updated"],
                         "the backup's declare, from the second host, is answered `updated` under the lock")
            report.equal(settled(f"{base}/leader", f"{network}:{backup_port}"), f"{network}:{backup_port}",
                         "the backup leads from then on")
            report.equal(read(f"{base}/host"), "127.0.0.1", "with nothing of the show moved: the first host is the main still")
            report.equal(read(f"{base}/secondHost"), network, "and the second the backup")
            report.equal(read("/godot/engine/errorCount"), errors_before, "and nothing refused")

            from_backup("/godot/cmd/mount/pair", ["/proc", "backup", "127.0.0.1", main_port, 0])
            report.equal(receive(backup, "/godot/paired"), [device, "updated"],
                         "the backup saying it is one of two is answered at the backup, the lock refusing nothing")

            from_backup("/godot/cmd/cue/fire", [cue])
            report.equal(receive(backup, "/proc/x"), [3], "the cue still reaches the backup")
            report.equal(receive(main, "/proc/x"), [3], "and the main, should it be there")

            # --- what is answered goes to the one that leads -----------------------
            from_backup("/godot/cmd/cue/capture", ["/proc", "cue", cue, cue, "Snap", "", "", "", "/proc/x", "i:4"])
            refused = receive(backup, "/godot/captured")
            report.check(refused is not None and refused[1] == "locked",
                         "a capture under the lock is refused at the backup, which asked", repr(refused))
            report.check(quiet(main, "/godot/captured"), "and the main hears nothing of it")
            common.wait_until(lambda: read("/godot/engine/errorCount") != errors_before)
            errors_now = read("/godot/engine/errorCount")

            # --- the main comes back and leads again -------------------------------
            from_main("/godot/cmd/mount/declare", ["/proc", main_port, 0, "Processor"])
            report.equal(receive(main, "/godot/declared"), [device, "updated"], "the main declaring again is answered `updated`")
            report.equal(settled(f"{base}/leader", f"127.0.0.1:{main_port}"), f"127.0.0.1:{main_port}", "and leads again")
            report.equal(read("/godot/engine/errorCount"), errors_now, "with nothing refused but that capture")

            time.sleep(0.2)

        main.close()
        backup.close()

        code, out, err = common.run_wfg("replay", str(log), f"--bundle={bundle}", f"--out={replayed}",
                                        f"--wfg-locale={locale}")
        report.equal(code, 0, "`wfg replay` makes the same show with no socket", (out + err).strip()[-2000:])

    return report.finish()


if __name__ == "__main__":
    locale = next((arg.split("=", 1)[1] for arg in sys.argv if arg.startswith("--wfg-locale=")), "C")
    sys.exit(run(locale))
