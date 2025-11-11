# PlatformIO pre-script: inject build-time config from .env as compile macros.
Import("env")  # type: ignore  # noqa: F821 — provided by PlatformIO SCons

from pathlib import Path


def strip_matching_quotes(value: str) -> str:
    if len(value) >= 2 and value[0] == value[-1] and value[0] in ('"', "'"):
        return value[1:-1]
    return value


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
        value = strip_matching_quotes(value.strip())
        values[key] = value
    return values


def getenv(name: str, dotenv: dict, default: str = "") -> str:
    # Prefer process env (Makefile CLI/environment exports); fall back to raw .env.
    value = env["ENV"].get(name)
    if value is None or value == "":
        value = dotenv.get(name, default)
    return value.strip()


root = Path(env["PROJECT_DIR"])
dotenv = load_dotenv(root / ".env")

ssid = getenv("WIFI_SSID", dotenv)
password = getenv("WIFI_PASSWORD", dotenv)
community = getenv("SNMP_COMMUNITY", dotenv, "public")
dht_type = getenv("DHT_TYPE", dotenv, "dht11").lower()
upload_speed = getenv("UPLOAD_SPEED", dotenv)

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
if dht_type not in ("dht11", "dht22"):
    raise SystemExit(
        f"Unsupported DHT_TYPE={dht_type!r}. Supported: dht11, dht22."
    )

if upload_speed:
    if not upload_speed.isdigit() or int(upload_speed) <= 0:
        raise SystemExit(
            f"Invalid UPLOAD_SPEED={upload_speed!r}. Must be a positive integer."
        )
    env.Replace(UPLOAD_SPEED=int(upload_speed))

sensor_define = "SENSOR_DHT22" if dht_type == "dht22" else "SENSOR_DHT11"

env.Append(
    CPPDEFINES=[
        ("WIFI_SSID", env.StringifyMacro(ssid)),
        ("WIFI_PASSWORD", env.StringifyMacro(password)),
        ("SNMP_COMMUNITY", env.StringifyMacro(community)),
        sensor_define,
    ]
)

oled = env["PIOENV"].endswith("_oled")
print(
    f"Build flags: env={env['PIOENV']}, DHT_TYPE={dht_type}, SSID={ssid!r}, "
    f"SNMP_COMMUNITY={community!r}, USE_OLED={int(oled)} "
    f"(password set, {len(password)} chars)"
)
