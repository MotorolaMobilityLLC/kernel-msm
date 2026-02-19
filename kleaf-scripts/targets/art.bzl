load("//build:msm_kernel_extensions.bzl", "define_bootsys_image")
load("//build/kernel/kleaf:kernel.bzl", "kernel_module_group")
load(":configs/art_consolidate.bzl", "art_consolidate_config")
load(":configs/art_perf.bzl", "art_perf_config")
load(":configs/art_tuivm.bzl", "art_tuivm_config")
load(":configs/art_tuivm_debug.bzl", "art_tuivm_debug_config")
load(":kleaf-scripts/android_16k_build.bzl", "define_16k_abl_alias", "define_16k_alias", "define_typical_16k_android_build")
load(":kleaf-scripts/android_build.bzl", "define_typical_abl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts", "vm_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "art"

def define_art():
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
                "ufshcd_core.uic_cmd_timeout=2000",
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
        define_16k_abl_alias(target_name, variant)

    define_typical_android_build(
        name = "art",
        consolidate_config = art_consolidate_config,
        perf_config = art_perf_config,
        consolidate_build_img_opts = consolidate_build_img_opts,
        perf_build_img_opts = perf_build_img_opts,
        consolidate_kwargs = {
            "config_path": "configs/art_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/art_perf.bzl",
        },
    )

    define_16k_alias(target_name)

    define_typical_16k_android_build(
        name = "art16k",
        consolidate_config = art_perf_config | art_consolidate_config,
        perf_config = art_perf_config,
        consolidate_build_img_opts = consolidate_build_img_opts,
        perf_build_img_opts = perf_build_img_opts,
    )

def define_art_tuivm():
    define_typical_vm_build(
        name = "art-tuivm",
        config = art_tuivm_config,
        debug_config = art_tuivm_debug_config,
        dtb_target = "art-tuivm",
    )

    # Additionally generate tuivm-only vm-bootsys.img and install into dist
    _vm_opts = vm_image_opts()
    for _v in ["debug-defconfig", "defconfig"]:
        define_bootsys_image("art-tuivm", _v, _vm_opts.vm_size_ext4, "tuivm")

def define_art_oemvm():
    define_typical_vm_build(
        name = "art-oemvm",
        config = art_tuivm_config,
        debug_config = art_tuivm_debug_config,
        dtb_target = "art-oemvm",
    )

    # Additionally generate oemvm-only vm-bootsys.img and install into dist
    _vm_opts = vm_image_opts()
    for _v in ["debug-defconfig", "defconfig"]:
        define_bootsys_image("art-oemvm", _v, _vm_opts.vm_size_ext4, "oemvm")
