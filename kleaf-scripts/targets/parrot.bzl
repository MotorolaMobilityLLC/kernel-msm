load("//build:msm_kernel_extensions.bzl", "define_bootsys_image")
load("//build/kernel/kleaf:kernel.bzl", "kernel_module_group")
load(":configs/parrot_consolidate.bzl", "parrot_consolidate_config")
load(":configs/parrot_perf.bzl", "parrot_perf_config")
load(":configs/parrot_tuivm.bzl", "parrot_tuivm_config")
load(":configs/parrot_tuivm_debug.bzl", "parrot_tuivm_debug_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_abl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts", "vm_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "parrot"

def define_parrot():
    for variant in la_variants:
        board_kernel_cmdline_extras = []
        board_bootconfig_extras = []
        kernel_vendor_cmdline_extras = ["bootconfig"]

        if variant == "consolidate":
            board_bootconfig_extras += ["androidboot.serialconsole=1"]
            board_kernel_cmdline_extras += [
                # do not sort
                "console=ttyMSM0,115200n8",
                "qcom_geni_serial.con_enabled=1",
                "earlycon",
            ]
            kernel_vendor_cmdline_extras += [
                # do not sort
                "console=ttyMSM0,115200n8",
                "qcom_geni_serial.con_enabled=1",
                "earlycon",
            ]

            consolidate_build_img_opts = boot_image_opts(
                earlycon_addr = "qcom_geni,0x00a9c000",
                kernel_vendor_cmdline_extras = kernel_vendor_cmdline_extras,
                board_kernel_cmdline_extras = board_kernel_cmdline_extras,
                board_bootconfig_extras = board_bootconfig_extras,
            )

        else:
            board_kernel_cmdline_extras += ["nosoftlockup console=ttynull qcom_geni_serial.con_enabled=0"]
            kernel_vendor_cmdline_extras += ["nosoftlockup console=ttynull qcom_geni_serial.con_enabled=0"]
            board_bootconfig_extras += ["androidboot.serialconsole=0"]

            perf_build_img_opts = boot_image_opts(
                earlycon_addr = "qcom_geni,0x00a9c000",
                kernel_vendor_cmdline_extras = kernel_vendor_cmdline_extras,
                board_kernel_cmdline_extras = board_kernel_cmdline_extras,
                board_bootconfig_extras = board_bootconfig_extras,
            )
        define_typical_abl(target_name, variant)

    define_typical_android_build(
        name = "parrot",
        consolidate_config = parrot_consolidate_config,
        perf_config = parrot_perf_config,
        consolidate_build_img_opts = consolidate_build_img_opts,
        perf_build_img_opts = perf_build_img_opts,
        consolidate_kwargs = {
            "config_path": "configs/parrot_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/parrot_perf.bzl",
        },
    )

def define_parrot_tuivm():
    define_typical_vm_build(
        name = "parrot-tuivm",
        config = parrot_tuivm_config,
        debug_config = parrot_tuivm_debug_config,
        dtb_target = "parrot-tuivm",
        debug_kwargs = {
            "config_path": "configs/parrot_tuivm_debug.bzl",
        },
        config_kwargs = {
            "config_path": "configs/parrot_tuivm.bzl",
        },
    )

    # Additionally generate tuivm-only vm-bootsys.img and install into dist
    _vm_opts = vm_image_opts()
    for _v in ["debug-defconfig", "defconfig"]:
        define_bootsys_image("parrot-tuivm", _v, _vm_opts.vm_size_ext4, "tuivm")
