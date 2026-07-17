load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load("//build:msm_kernel_extensions.bzl", "define_extras", "get_vendor_ramdisk_binaries")
load("//build/kernel/kleaf:hermetic_tools.bzl", "hermetic_genrule")
load(
    "//build/kernel/kleaf:kernel.bzl",
    "ddk_headers",
    "initramfs",
    "kernel_unstripped_modules_archive",
    "merged_kernel_uapi_headers",
    "vendor_boot_image",
)
load(":kleaf-scripts/abl.bzl", "define_abl_dist")
load(":kleaf-scripts/generic_le.bzl", "define_le", "define_qcom_le")
load(":kleaf-scripts/msm_common.bzl", "define_combined_config", "get_out_dir")
load(":kleaf-scripts/msm_dtc.bzl", "define_dtc_dist")
load(":qcom_modules.bzl", "registry")

def define_single_le_build(
        name,
        variant,
        config_fragment,
        base_kernel,
        dtb_target = None,
        ddk_config_deps = None,
        implicit_config_fragment = None,
        config_path = None):
    stem = "{}_{}".format(name, variant)
    modules = registry.define_modules(
        stem,
        config_fragment,
        base_kernel,
        ddk_config_deps,
        implicit_config_fragment,
        config_path = config_path,
    )

    dtb_bins = []
    dist_data = []

    if dtb_target:
        dtb_list, dtbo_list = define_qcom_le(
            stem = stem,
            target = dtb_target,
            defconfig = ":arch/arm64/configs/generic_le_defconfig",
        )
        dtb_bins = ["//qcom/opensource/devicetree:{}_dt_files".format(dtb_target)]
        dist_data = ["{}_dtb_image".format(stem), "{}_dtbo_image".format(stem)]
    else:
        dtb_list = None
        dtbo_list = None

    native.alias(
        name = "{}_abl".format(stem),
        actual = "//bootable/bootloader/edk2:{}_abl".format(stem),
    )

    define_combined_config(stem = stem, base_kernel = base_kernel)

    initramfs(
        name = "{}_initramfs".format(stem),
        kernel_modules_install = ":{}_modules_install".format(stem),
        modules_list = "modules-lists/modules.list.msm.{}".format(name),
    )

    vendor_boot_image(
        name = "{}_images".format(stem),
        kernel_build = ":{}_base_kernel".format(stem),
        build_boot = True,
        initramfs = ":{}_initramfs".format(stem),
        vendor_ramdisk_binaries = get_vendor_ramdisk_binaries(stem, flavor = "le"),
        dtb_image = ":{}_dtb_image".format(stem) if dtb_target else None,
        unpack_ramdisk = True,
        outs = ["boot.img"],
    )

    hermetic_genrule(
        name = "{}_merge_msm_uapi_headers".format(stem),
        srcs = [
            # do not sort
            ":{}_merged_kernel_uapi_headers".format(stem),
            "msm_uapi_headers",
        ],
        outs = ["{}_kernel-uapi-headers.tar.gz".format(stem)],
        cmd = """
            mkdir -p intermediate_dir
            for file in $(SRCS)
            do
            tar xf $$file -C intermediate_dir
            done
            tar czf $(OUTS) -C intermediate_dir usr/
            rm -rf intermediate_dir
        """,
    )

    merged_kernel_uapi_headers(
        name = "{}_merged_kernel_uapi_headers".format(stem),
        kernel_build = ":{}_base_kernel".format(stem),
    )

    hermetic_genrule(
        name = "{}_tar_kernel_headers".format(stem),
        srcs = [
            # do not sort
            ":additional_msm_headers",
            "//common:all_headers",
        ],
        outs = ["{}_kernel-headers.tar.gz".format(stem)],
        cmd = """
            mkdir -p kernel-headers
            for file in $(SRCS)
            do
            cp -D $$file kernel-headers
            done
            tar czf $(OUTS) kernel-headers
            rm -rf kernel-headers
        """,
    )

    kernel_unstripped_modules_archive(
        name = "{}_unstripped_modules_archive".format(stem),
        kernel_build = ":{}_base_kernel".format(stem),
        kernel_modules = [":{}_all_modules".format(stem)],
    )

    dist_data += [
        ":{}_images".format(stem),
        ":{}_initramfs".format(stem),
        "{}_merge_msm_uapi_headers".format(stem),
        "{}_tar_kernel_headers".format(stem),
        ":signing_key",
        ":verity_key",
        "{}_unstripped_modules_archive".format(stem),
        "{}/utsrelease.h".format(base_kernel),
        "{}/Module.symvers".format(base_kernel),
        "{}/vmlinux".format(base_kernel),
        "{}/System.map".format(base_kernel),
        "{}/Image".format(base_kernel),
        "{}_combined_config".format(stem),
        ":{}_modules_install".format(stem),
    ]

    pkg_files(
        name = stem + "_dist_files",
        srcs = dist_data,
        visibility = ["//visibility:private"],
        strip_prefix = strip_prefix.files_only(),
    )

    pkg_install(
        name = "{}_dist".format(stem),
        srcs = [":{}_dist_files".format(stem)] + dtb_bins,
        destdir = "{}/dist".format(get_out_dir(name, variant)),
    )

    define_abl_dist(stem, name, variant)

    define_dtc_dist(stem, name, variant)

    define_extras(stem)

def define_le_build(
        name,
        configs,
        **kwargs):
    for (variant, options) in configs.items():
        define_single_le_build(
            name = name,
            variant = variant,
            **(options | kwargs)
        )

def define_typical_le_build(
        name,
        build_config,
        config,
        debug_config,
        perf_kwargs = None,
        debug_kwargs = None,
        **kwargs):
    """Define a typical LE build target.

    Defines a typical LE build with two variants: one optimized for
    performance and another that has uses the debug(consolidate) kernel.

    Args:
      name: The name of this target.
      build_config: Target specific build.config.msm.<target_name> file.
      config: The configuration to use when building the performance (GKI)
        build.
      debug_config: The configuration to use when building the
        consolidate (debug) build.
      perf_kwargs: Additional keyword arguments to pass to
        `define_single_le_build` when building the performance variant.
      debug_kwargs: Additional keyword arguments to pass to
        `define_single_le_build` when building the consolidate variant.
      **kwargs: Additional keyword arguments to pass to
        `define_single_le_build` for all variants.
    """

    define_le(name, build_config)

    if perf_kwargs == None:
        perf_kwargs = dict()
    if debug_kwargs == None:
        debug_kwargs = dict()

    # See b/370450569#comment34
    common_info = "{}_common_info".format(name)
    ddk_headers(
        name = common_info,
        kconfigs = [":kconfig.msm.generated"],
        defconfigs = [":{}_defconfig_defconfig".format(name)],
    )

    define_le_build(
        name,
        configs = {
            "defconfig": {
                "config_fragment": config,
                "base_kernel": "//soc-repo:{}_kernel_aarch64_le".format(name),
                "ddk_config_deps": [common_info],
            } | perf_kwargs,
            "debug-defconfig": {
                "config_fragment": debug_config,
                "base_kernel": "//soc-repo:{}_kernel_aarch64_le_debug".format(name),
                "ddk_config_deps": [common_info],
                "implicit_config_fragment": config,
            } | debug_kwargs,
        },
        dtb_target = name,
        **kwargs
    )
