load(":configs/art_tuivm.bzl", "art_tuivm_config")

art_tuivm_debug_config = art_tuivm_config | {
    # keep sorted
    "CONFIG_CMDLINE_FORCE": "n",
    "CONFIG_MSM_GPI_DMA_DEBUG": "y",
    "CONFIG_QCOM_VM_ALIVE_LOG_ENCRYPT": "n",
}
