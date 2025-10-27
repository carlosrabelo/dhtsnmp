# PlatformIO pre-script: inject secrets from .env as compile macros.
Import("env")  # type: ignore  # noqa: F821 — provided by PlatformIO SCons

from pathlib import Path


def load_dotenv(path: Path) -> dict:
    values = {}
    if not path.is_file():
        return values
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, _, value = line.partition("=")
        key = key.strip()
        value = value.strip().strip('"').strip("'")
        values[key] = value
    return values


def getenv(name: str, dotenv: dict, default: str = "") -> str:
    # Prefer process env (Makefile exports); fall back to .env file.
    value = env["ENV"].get(name) or dotenv.get(name) or default
    return value.strip()


root = Path(env["PROJECT_DIR"])
dotenv = load_dotenv(root / ".env")

ssid = getenv("WIFI_SSID", dotenv)
password = getenv("WIFI_PASSWORD", dotenv)
community = getenv("SNMP_COMMUNITY", dotenv, "public")

if not ssid:
    raise SystemExit(
        "WIFI_SSID is empty. Set it in .env (see .env.example) and rebuild."
    )
if not password:
    raise SystemExit(
        "WIFI_PASSWORD is empty. Set it in .env (see .env.example) and rebuild."
    )
if not community:
    raise SystemExit(
        "SNMP_COMMUNITY is empty. Set it in .env (see .env.example) and rebuild."
    )

env.Append(
    CPPDEFINES=[
        ("WIFI_SSID", env.StringifyMacro(ssid)),
        ("WIFI_PASSWORD", env.StringifyMacro(password)),
        ("SNMP_COMMUNITY", env.StringifyMacro(community)),
    ]
)

oled = env["PIOENV"].endswith("_oled")
print(
    f"Build flags: env={env['PIOENV']}, SSID={ssid!r}, "
    f"SNMP_COMMUNITY={community!r}, USE_OLED={int(oled)} "
    f"(password set, {len(password)} chars)"
)
