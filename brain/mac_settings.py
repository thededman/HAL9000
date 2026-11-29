"""HAL Mac's settings file: where the brain is and the key they share.

    python -m brain.mac_settings "PATH/config.txt"

tools/hal_mac.sh runs it. The address, port and key are taken from the brain's own settings
(brain/.env) on this computer; any other line already in his file (his volume, say) is kept.
The key is never shown, and the file ends up private (mode 600).
"""
import os
import pathlib
import sys
import tempfile

from . import config

_OURS = ("brain_host", "brain_port", "brain_key", "brain")


def settings_text(old: str, port: int, key: str) -> str:
    """His settings with the brain's three lines put right and every other line kept."""
    kept = [line for line in old.splitlines() if line.split("=", 1)[0].strip() not in _OURS]
    while kept and not kept[-1].strip():
        kept.pop()
    lines = kept + ["brain_host=127.0.0.1", f"brain_port={port}"] + ([f"brain_key={key}"] if key else [])
    return "\n".join(lines) + "\n"


def write(path, env: dict[str, str]) -> tuple[int, bool]:
    """Write his settings from the brain's; returns the port, and whether a key went in."""
    path = pathlib.Path(path)
    key = env.get("HAL_BRAIN_KEY", "")
    key = key if config.valid_key(key) else ""
    port = config.port_from(env)
    try:
        old = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        old = ""
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=".config.")  # created with mode 600
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(settings_text(old, port, key))
        os.replace(tmp, path)
    except BaseException:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise
    return port, bool(key)


def main(argv) -> int:
    if len(argv) != 2:
        print(__doc__.strip().splitlines()[2].strip())
        return 2
    port, keyed = write(argv[1], config.read_env())
    print(f"His settings: the brain is at 127.0.0.1, port {port}; "
          + ("they share its key." if keyed else "no key (the brain isn't paired, so it asks for none)."))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
