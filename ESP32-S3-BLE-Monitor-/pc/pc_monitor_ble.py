"""Send desktop metrics to an ESP32-S3 over Bluetooth LE (no COM port)."""
import argparse
import asyncio
from datetime import datetime
import time
import sys
import traceback
import logging

import psutil
from bleak import BleakClient, BleakScanner
from gpu_metrics import GpuReader

SERVICE_UUID = "b54b0001-6f0a-4c3d-9e8f-1d2a3b4c5d6e"
DATA_UUID = "b54b0002-6f0a-4c3d-9e8f-1d2a3b4c5d6e"


async def send_packet(client, characteristic, packet):
    # 20-byte pieces also work with the minimum BLE ATT MTU (23 bytes).
    for offset in range(0, len(packet), 20):
        await asyncio.wait_for(
            client.write_gatt_char(characteristic, packet[offset:offset + 20], response=True),
            timeout=15,
        )


async def monitor(args, gpu_reader):
    if args.gpu_test:
        print(f"GPU: {gpu_reader.name}")
        if gpu_reader.reason:
            print(f"GPU unavailable: {gpu_reader.reason}")
        for _ in range(3):
            print(gpu_reader.read())
            await asyncio.sleep(1)
        print("GPU utilization/temp: percent/C; VRAM: MiB. -1 means unavailable.")
        return
    if args.scan:
        devices = await BleakScanner.discover(timeout=8, return_adv=True)
        for device, advertisement in devices.values():
            print(f"{device.address}  {advertisement.local_name or device.name or '(unnamed)'}")
        return

    print(f"GPU: {gpu_reader.name}")
    if gpu_reader.reason:
        print(f"GPU unavailable: {gpu_reader.reason}; CPU/RAM monitoring will continue.")
    while True:
        phase = "scan"
        try:
            print(f"Scanning for {args.name}...")
            if args.address:
                device = await BleakScanner.find_device_by_address(args.address, timeout=10)
            else:
                device = await BleakScanner.find_device_by_filter(
                    lambda device, adv: adv.local_name == args.name
                    and SERVICE_UUID in [uuid.lower() for uuid in adv.service_uuids],
                    timeout=10,
                )
            if device is None:
                print("Device not found. Check board power and Bluetooth; retrying...")
                await asyncio.sleep(3)
                continue
            print(f"Found: {device.name or args.name} [{device.address}]", flush=True)
            print(f"Connecting to monitor service (timeout {args.connect_timeout:g}s, pair={args.pair})...", flush=True)
            phase = "connect / discover services"
            options = {}
            if sys.platform == "win32" and args.cache != "auto":
                options["winrt"] = {"use_cached_services": args.cache == "cached"}
            if args.service_filter:
                options["services"] = [SERVICE_UUID]
            async with BleakClient(
                device, timeout=args.connect_timeout, pair=args.pair, **options
            ) as client:
                print("Connected. Checking data characteristic...", flush=True)
                phase = "find data characteristic"
                characteristic = client.services.get_characteristic(DATA_UUID)
                if characteristic is None or "write" not in characteristic.properties:
                    for service in client.services:
                        print(f"Service: {service.uuid}")
                        for item in service.characteristics:
                            print(f"  Characteristic: {item.uuid} {item.properties}")
                    raise RuntimeError("Monitoring characteristic missing. Check BLE firmware.")
                print(f"Connected: {device.address}. Sending once per second. Ctrl+C stops.")
                sent = 0
                psutil.cpu_percent(interval=None)
                previous = psutil.net_io_counters()
                previous_time = time.monotonic()
                while client.is_connected:
                    phase = "collect PC metrics"
                    await asyncio.sleep(1)
                    gpu = await asyncio.to_thread(gpu_reader.read)
                    current_time = time.monotonic()
                    counters = psutil.net_io_counters()
                    elapsed = max(current_time - previous_time, 0.001)
                    down = max(0, counters.bytes_recv - previous.bytes_recv) / elapsed / 1024
                    up = max(0, counters.bytes_sent - previous.bytes_sent) / elapsed / 1024
                    now = datetime.now()
                    packet = (
                        f"M2,{psutil.cpu_percent(interval=None):.1f},"
                        f"{psutil.virtual_memory().percent:.1f},"
                        f"{gpu['gpu']:.1f},{gpu['temp']:.1f},"
                        f"{gpu['vram_used']:.1f},{gpu['vram_total']:.1f},"
                        f"{down:.1f},{up:.1f},{now.hour},{now.minute},{now.second}\n"
                    ).encode("ascii")
                    phase = "write monitoring data"
                    await send_packet(client, characteristic, packet)
                    sent += 1
                    if sent == 1 or args.verbose:
                        print(f"Sent #{sent}: {packet.decode('ascii').strip()}", flush=True)
                        if sent == 1:
                            print("GATT writes completed; check whether the screen says BLE DATA ONLINE.")
                    previous, previous_time = counters, current_time
                print("Disconnected. Reconnecting...")
        except Exception as exc:
            print(f"Bluetooth error [{phase}]: {type(exc).__name__}: {exc!r}", flush=True)
            if args.verbose:
                traceback.print_exc()
            print("Retrying in 3 seconds...")
        await asyncio.sleep(3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", default="S3-Desktop-N1", help="BLE advertised device name")
    parser.add_argument("--address", help="Optional address, useful with multiple boards")
    parser.add_argument("--scan", action="store_true", help="List nearby advertising BLE devices")
    parser.add_argument("--gpu-index", type=int, default=0, help="NVIDIA GPU index (default: 0)")
    parser.add_argument("--gpu-test", action="store_true", help="Print GPU metrics without connecting over BLE")
    parser.add_argument("--connect-timeout", type=float, default=60, help="BLE connection/service discovery timeout in seconds")
    parser.add_argument("--verbose", action="store_true", help="Show exception tracebacks and each transmitted packet")
    parser.add_argument("--pair", action="store_true", help="Request OS pairing before service discovery (Windows/Linux)")
    parser.add_argument("--cache", choices=("auto", "cached", "uncached"), default="auto", help="Windows GATT cache mode; default leaves the choice to Windows")
    parser.add_argument("--service-filter", action="store_true", help="Resolve only the monitor service (off by default)")
    parser.add_argument("--bleak-debug", action="store_true", help="Enable Bleak backend debug logging")
    args = parser.parse_args()
    if args.bleak_debug:
        logging.basicConfig(level=logging.DEBUG, format="%(asctime)s %(name)s %(levelname)s %(message)s")
    if args.gpu_index < 0:
        parser.error("--gpu-index must be non-negative")
    if not 1 <= args.connect_timeout <= 300:
        parser.error("--connect-timeout must be between 1 and 300 seconds")
    gpu_reader = GpuReader(args.gpu_index)
    try:
        asyncio.run(monitor(args, gpu_reader))
    except KeyboardInterrupt:
        print("Stopped.")
    finally:
        gpu_reader.close()


if __name__ == "__main__":
    main()

