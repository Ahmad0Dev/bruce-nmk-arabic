Import("env")

# The Arduino ESP32 framework injects -fno-lto into LINKFLAGS to prevent LTO
# at link time. Remove it so GCC can perform whole-program LTO optimization
# across all LTO IR objects (user code + framework Arduino source).
# Prebuilt ESP-IDF archives (libfreertos.a etc.) are regular objects and
# participate in LTO linking transparently.
flags = env.get("LINKFLAGS", [])
# Link-only parallelism: reuse existing objects and run up to 12 LTRANS jobs.
# No compile optimization flags or feature gates are changed here.
flags = [f for f in flags if f != "-fno-lto" and f != "-flto" and not str(f).startswith("-flto=")]
env.Replace(LINKFLAGS=flags + ["-flto=12"])
