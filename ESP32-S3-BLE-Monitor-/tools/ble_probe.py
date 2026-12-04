"""One BLE connection attempt using library defaults, without GPU or monitor code."""
import argparse
import asyncio
import importlib.metadata
import logging
import platform
import sys
import traceback

from bleak import BleakClient, BleakScanner

DATA_UUID = "b54b0002-6f0a-4c3d-9e8f-1d2a3b4c5d6e"


async def probe(args):
    print(f"Python: {sys.version.split()[0]}; Windows/platform: {platform.platform()}", flush=True)
    for package in ("bleak", "winrt-runtime", "winrt-Windows.Devices.Bluetooth", "winrt-Windows.Devices.Bluetooth.GenericAttributeProfile"):
        try:
            print(f"{package}: {importlib.metadata.version(package)}", flush=True)
        except importlib.metadata.PackageNotFoundError:
            pass
    print(f"Scanning for {args.address or args.name}; one attempt only...", flush=True)
    devices = await BleakScanner.discover(timeout=args.scan_time, return_adv=True)
    print(f"SCAN COMPLETE: {len(devices)} advertising BLE device(s).", flush=True)
    device = None
    for candidate, advertisement in devices.values():
        name = advertisement.local_name or candidate.name or "(no name)"
        matches = candidate.address.lower() == args.address.lower() if args.address else name == args.name
        if args.scan_only or matches:
            print(f"{'TARGET' if matches else 'NEARBY'}: {candidate.address} name={name!r} RSSI={advertisement.rssi} dBm", flush=True)
        if matches:
            device = candidate
    if device is None:
        print("TARGET NOT FOUND: no matching advertisement was received in this scan. No connection attempted.", flush=True)
        return 2
    if args.scan_only:
        print("SCAN ONLY: target found; no connection attempted.", flush=True)
        return 0
    print(f"FOUND: {device.name} [{device.address}]", flush=True)
    options = {"timeout": args.timeout}
    if args.pair:
        options["pair"] = True
    if sys.platform == "win32" and args.cache != "auto":
        options["winrt"] = {"use_cached_services": args.cache == "cached"}
    # No service filter, no GPU imports, no background reconnect loop.
    print(f"OPTIONS: cache={args.cache}, pair={args.pair}, no service filter", flush=True)
    if args.debug:
        logging.basicConfig(level=logging.DEBUG, format="%(asctime)s %(name)s %(levelname)s %(message)s")
    client = BleakClient(device, **options)
    try:
        await client.connect()
        print(f"CONNECTED; MTU={client.mtu_size}", flush=True)
        for service in client.services:
            print(f"SERVICE {service.uuid}", flush=True)
            for characteristic in service.characteristics:
                print(f"  CHAR {characteristic.uuid} {characteristic.properties}", flush=True)
        characteristic = client.services.get_characteristic(DATA_UUID)
        if characteristic is None:
            print("FAIL: connection succeeded, but project data characteristic is missing.", flush=True)
            return 3
        if "read" in characteristic.properties:
            value = await asyncio.wait_for(client.read_gatt_char(characteristic), timeout=10)
            print(f"READ: {bytes(value)!r}", flush=True)
        print("PASS: GATT discovery succeeded. Probe sends no CPU/GPU data and now disconnects.", flush=True)
        return 0
    finally:
        try:
            await asyncio.wait_for(client.disconnect(), timeout=10)
        except Exception as exc:
            print(f"Cleanup: {type(exc).__name__}: {exc!r}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", default="S3-Desktop-N1")
    parser.add_argument("--address", help="Match the known device address instead of its name")
    parser.add_argument("--scan-only", action="store_true", help="List advertising devices without connecting")
    parser.add_argument("--scan-time", type=float, default=15)
    parser.add_argument("--cache", choices=("auto", "cached", "uncached"), default="auto")
    parser.add_argument("--pair", action="store_true")
    parser.add_argument("--debug", action="store_true")
    parser.add_argument("--timeout", type=float, default=30)
    args = parser.parse_args()
    if not 1 <= args.timeout <= 120:
        parser.error("--timeout must be between 1 and 120 seconds")
    if not 1 <= args.scan_time <= 60:
        parser.error("--scan-time must be between 1 and 60 seconds")
    try:
        return asyncio.run(probe(args))
    except KeyboardInterrupt:
        print("Stopped.")
        return 130
    except Exception as exc:
        print(f"FAIL: {type(exc).__name__}: {exc!r}", flush=True)
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
