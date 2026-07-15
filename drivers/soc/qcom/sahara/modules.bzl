def register_modules(registry):
    registry.register(
        name = "drivers/soc/qcom/sahara/qcom_sahara",
        out = "qcom_sahara.ko",
        config = "CONFIG_QCOM_SAHARA_PROTOCOL",
        srcs = [
            # do not sort
            "drivers/soc/qcom/sahara/sahara.c",
            "drivers/soc/qcom/sahara/sahara_image_table.c",
        ],
        deps = [
            # do not sort
            "drivers/bus/mhi/host/mhi",
            "kernel/trace/qcom_ipc_logging",
        ],
    )
