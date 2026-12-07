# USB (DFU) upload without pressing BOOT: before dfu-util runs, a board that is running this
# firmware is sent `dfu` on its USB serial port and reboots into the ROM bootloader.  A blank
# board, one whose firmware does not start, or one whose port another program holds open has to
# be put there by hand (hold BOOT, press RESET): the upload waits WAIT_S seconds for that, and
# stops with an explanation instead of dfu-util's "No DFU capable USB device available".
import subprocess
import time

Import("env")  # noqa: F821  (provided by PlatformIO)

WAIT_S = 20
CDC = (0x0483, 0x5740)  # this firmware's USB serial port
BY_HAND = "hold BOOT, press and release RESET, then let go of BOOT"


def dfu_util(env):
    path = env.subst("$UPLOADER")
    if path and "dfu-util" in path:
        return path.strip('"')
    return env.PioPlatform().get_package_dir("tool-dfuutil") + "/bin/dfu-util"


def bootloader_present(tool):
    try:
        out = subprocess.run([tool, "-l"], capture_output=True, text=True, timeout=10).stdout
    except Exception:
        return False
    return "0483:df11" in out.lower()


def port_holder(port):
    """Name of the program that has the port open (macOS / Linux), or ''."""
    try:
        out = subprocess.run(["lsof", "-Fc", port], capture_output=True, text=True, timeout=5).stdout
    except Exception:
        return ""
    names = [line[1:] for line in out.splitlines() if line.startswith("c")]
    return names[0] if names else ""


def ask_board(port):
    """Send `dfu`; False if the port could not be opened."""
    import serial

    try:
        with serial.Serial(port, 115200, timeout=0.5) as s:
            s.write(b"\r\ndfu\r\n")
            s.flush()
            time.sleep(0.2)
        return True
    except Exception as e:
        holder = port_holder(port)
        print(f"  {port} is in use{f' by {holder}' if holder else ''} ({e.__class__.__name__}).")
        if holder.lower().startswith(("google", "chrome", "microsoft", "edge")):
            print("  That is the web test bench: click 断开 there (or close its tab), then upload again.")
        else:
            print("  Close the serial monitor / program that has it open, then upload again.")
        return False


def enter_bootloader(source, target, env):
    tool = dfu_util(env)
    if bootloader_present(tool):
        print("STM32 BOOTLOADER is already there")
        return 0

    from serial.tools import list_ports

    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == CDC]
    if ports:
        print(f"Sending 'dfu' to {ports[0]} (the board reboots into its USB bootloader)")
        if not ask_board(ports[0]):
            print(f"  Or put the board into the bootloader by hand now: {BY_HAND}.")
    else:
        print(f"No running FlapFC board found. Put it into the bootloader by hand now: {BY_HAND}.")

    print(f"Waiting up to {WAIT_S} s for STM32 BOOTLOADER (USB 0483:df11)...")
    t0 = time.time()
    while time.time() - t0 < WAIT_S:
        if bootloader_present(tool):
            print("STM32 BOOTLOADER found")
            time.sleep(0.3)
            return 0
        time.sleep(0.5)
    print(f"\nNo bootloader after {WAIT_S} s, nothing was written. Fix the above and upload again.")
    return 1  # stops the upload here


if env.GetProjectOption("upload_protocol", "") == "dfu":  # noqa: F821
    env.AddPreAction("upload", enter_bootloader)  # noqa: F821
