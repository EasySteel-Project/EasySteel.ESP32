Import("env")
import os

gcc_package = env.PioPlatform().get_package_dir("toolchain-gccmingw32")
if gcc_package:
    env.PrependENVPath("PATH", os.path.join(gcc_package, "bin"))
env.Append(LINKFLAGS=["-static", "-static-libgcc", "-static-libstdc++"])
env.Append(LIBS=["ws2_32", "bcrypt"])
