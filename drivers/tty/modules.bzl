load(":drivers/tty/hvc/modules.bzl", register_hvc = "register_modules")
load(":drivers/tty/serial/modules.bzl", register_serial = "register_modules")

def register_modules(registry):
    register_hvc(registry)
    register_serial(registry)
    registry.register(
        name = "drivers/tty/rpmsg_tty",
        out = "rpmsg_tty.ko",
        config = "CONFIG_RPMSG_TTY",
        srcs = [
            # do not sort
            "drivers/tty/rpmsg_tty.c",
        ],
        deps = [
            # do not sort
        ],
    )
