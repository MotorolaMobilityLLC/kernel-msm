def register_modules(registry):
    registry.register(
        name = "drivers/usb/typec/mux/gpio-sbu-mux",
        out = "gpio-sbu-mux.ko",
        config = "CONFIG_TYPEC_MUX_GPIO_SBU",
        srcs = [
            # do not sort
            "drivers/usb/typec/mux/gpio-sbu-mux.c",
        ],
        deps = [
            # do not sort
        ],
    )
