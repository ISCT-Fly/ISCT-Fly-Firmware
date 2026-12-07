# Puts the commit the firmware is built from into the binary as FW_GIT ("abc1234", or
# "abc1234+" when there are uncommitted changes).  The firmware reports it in its banner and
# in `info`, and the web test bench compares it with the latest published build.
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO)


def git(*args):
    try:
        out = subprocess.check_output(["git", *args], cwd=env["PROJECT_DIR"], stderr=subprocess.DEVNULL)  # noqa: F821
        return out.decode().strip()
    except Exception:
        return ""


sha = git("rev-parse", "--short=7", "HEAD") or "unknown"
if sha != "unknown" and git("status", "--porcelain", "--untracked-files=no"):
    sha += "+"
env.Append(CPPDEFINES=[("FW_GIT", env.StringifyMacro(sha))])  # noqa: F821
