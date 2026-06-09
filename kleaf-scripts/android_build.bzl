load("@bazel_skylib//rules:copy_file.bzl", "copy_file")
load("@bazel_skylib//rules:write_file.bzl", "write_file")
load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load("//build:msm_kernel_extensions.bzl", "define_extras", "export_init_boot_prebuilt", "get_vendor_ramdisk_binaries")
load("//build/kernel/kleaf:hermetic_tools.bzl", "hermetic_genrule")
load(
    "//build/kernel/kleaf:kernel.bzl",
    "ddk_headers",
    "initramfs",
    "kernel_build_config",
    "merged_kernel_uapi_headers",
    "super_image",
    "system_dlkm_image",
    "unsparsed_image",
    "vendor_boot_image",
    "vendor_dlkm_image",
)
load(":kleaf-scripts/abl.bzl", "define_abl_dist")
load(":kleaf-scripts/avb_boot_img.bzl", "avb_sign_boot_image")
load(":kleaf-scripts/consolidate.bzl", "define_consolidated_kernel")
load(":kleaf-scripts/dtbs.bzl", "define_qcom_dtbs")
load(":kleaf-scripts/modules_unprotected.bzl", "get_unprotected_vendor_modules_list")
load(":kleaf-scripts/msm_common.bzl", "define_combined_config", "get_out_dir")
load(":kleaf-scripts/msm_dtc.bzl", "define_dtc_dist")
load(":kleaf-scripts/techpack_modules.bzl", "define_techpack_modules")
load(":qcom_modules.bzl", "registry")

def define_common_android_rules():
    define_consolidated_kernel(name = "kernel_aarch64_consolidate", page_size = "4k")

    define_consolidated_kernel(name = "kernel_aarch64_consolidate_16k", page_size = "16k")

def define_typical_abl(
        msm_target,
        variant):
    stem = "{}_{}".format(msm_target, variant)

    native.alias(
        name = "{}_abl".format(stem),
        actual = "//bootable/bootloader/edk2:{}_abl".format(stem),
    )

    define_abl_dist(stem, msm_target, variant)

def define_single_android_build(
        name,
        variant,
        config_fragment,
        base_kernel,
        page_size,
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

    dist_data = []
    dtb_bins = []

    # Build and install dtbs, and related images
    if dtb_target:
        define_qcom_dtbs(
            stem = stem,
            target = dtb_target,
        )
        dist_data = ["{}_dtb_image".format(stem), "{}_dtbo_image".format(stem)]
        dtb_bins = ["//qcom/opensource/devicetree:{}_dt_files".format(dtb_target)]

    consolidate_bootconfig = ["androidboot.first_stage_console=1", "androidboot.hardware=qcom_kp", "androidboot.serialconsole=1"]

    consolidate_kernel_cmdline = '"console=ttyMSM0,115200n8 qcom_geni_serial.con_enabled=1 earlycon=qcom_geni,0x00a9C000 ufshcd_core.uic_cmd_timeout=2000 bootconfig"'

    perf_bootconfig = ["androidboot.first_stage_console=1", "androidboot.hardware=qcom_kp", "androidboot.serialconsole=1"]

    perf_kernel_cmdline = '"nosoftlockup console=ttynull qcom_geni_serial.con_enabled=0 bootconfig"'

    define_combined_config(stem = stem, base_kernel = base_kernel)

    # GKI KUnit modules are built as module_implicit_outs of the consolidated
    # kernel but intentionally omitted from system_dlkm by ACK design
    # (gki_system_dlkm_modules_arm64 excludes them). Without an explicit
    # vendor_dlkm blocklist they fall through into vendor_dlkm. This list
    # mirrors _KUNIT_FRAMEWORK_MODULES + _KUNIT_COMMON_MODULES_LIST +
    # _KUNIT_CLK_MODULES_LIST for arm64 from common/bazel/modules_private.bzl.
    _KUNIT_BLOCKLIST_ENTRIES = [
        "blocklist binder_alloc_kunit",
        "blocklist clk-gate_test",
        "blocklist clk-test",
        "blocklist clk_kunit_helpers",
        "blocklist dev_addr_lists_test",
        "blocklist ext4-inode-test",
        "blocklist fat_test",
        "blocklist hid-uclogic-test",
        "blocklist iio-test-format",
        "blocklist input_test",
        "blocklist kunit",
        "blocklist kunit-example-test",
        "blocklist kunit-test",
        "blocklist of_kunit_helpers",
        "blocklist platform-test",
        "blocklist regmap-kunit",
        "blocklist regmap-ram",
        "blocklist regmap-raw-ram",
        "blocklist soc-topology-test",
        "blocklist soc-utils-test",
        "blocklist test_rtc_lib",
        "blocklist time_test",
        "",
    ]

    hermetic_genrule(
        name = "{}_vendor_dlkm_combined_blocklist".format(stem),
        srcs = ["modules-lists/modules.vendor_blocklist.msm.{}".format(name)],
        outs = ["{}_vendor_dlkm_combined_blocklist.txt".format(stem)],
        cmd = "{{ cat $(SRCS); printf '%s\\n' {entries}; }} > $@".format(
            entries = " ".join(["'{}'".format(e) for e in _KUNIT_BLOCKLIST_ENTRIES if e]),
        ),
    )

    system_dlkm_image(
        name = "{}_system_dlkm".format(stem),
        kernel_modules_install = ":{}_modules_install".format(stem),
        base = None,
        modules_list = "//common:gki_system_dlkm_modules_arm64",
        modules_blocklist = "modules-lists/modules.systemdlkm_blocklist.msm.{}".format(name),
        build_flatten = True,
    )

    vendor_dlkm_image(
        name = "{}_vendor_dlkm".format(stem),
        kernel_modules_install = ":{}_modules_install".format(stem),
        modules_blocklist = ":{}_vendor_dlkm_combined_blocklist".format(stem),
        vendor_boot_modules_load = "{}_initramfs".format(stem),
        archive = True,
        build_flatten = False,
        dedup_dlkm_modules = True,
        system_dlkm_image = "{}_system_dlkm".format(stem),
        base_system_dlkm_image = "{}_system_dlkm".format(stem),
        create_modules_order = True,
    )

    initramfs(
        name = "{}_initramfs".format(stem),
        kernel_modules_install = "{}_modules_install".format(stem),
        modules_list = "modules-lists/modules.list.msm.{}".format(name),
        create_modules_order = True,
        trim_unused_modules = True,
        vendor_boot_name = "vendor_boot",
    )

    vendor_boot_image(
        name = "{}_vendor_boot".format(stem),
        outs = ["vendor_boot.img"],
        kernel_build = "{}_base_kernel".format(stem),
        unpack_ramdisk = True,
        dtb_image = ":{}_dtb_image".format(stem),
        vendor_ramdisk_binaries = get_vendor_ramdisk_binaries(stem),
        initramfs = ":{}_initramfs".format(stem),
        header_version = 4,
        vendor_bootconfig = consolidate_bootconfig if "consolidate" in stem else perf_bootconfig,
        kernel_vendor_cmdline = consolidate_kernel_cmdline if "consolidate" in stem else perf_kernel_cmdline,
        ramdisk_compression = "lz4",
        ramdisk_compression_args = "-12",
    )

    hermetic_genrule(
        name = "{}_extra_cmdline".format(stem),
        outs = ["board_extra_cmdline_{}".format(stem)],
        cmd = """
	    echo {cmdline} > "$@"
	""".format(cmdline = consolidate_kernel_cmdline if "consolidate" in stem else perf_kernel_cmdline),
    )

    hermetic_genrule(
        name = "{}_extra_bootconfig".format(stem),
        outs = ["board_extra_bootconfig_{}".format(stem)],
        cmd = """
	    cat > "$@" << 'EOF'
{bootconfig}
EOF
	""".format(bootconfig = "androidboot.serialconsole=1" if "consolidate" in stem else "androidboot.serialconsole=0"),
    )

    copy_file(
        name = "{}_system_dlkm_blocklist".format(stem),
        src = "modules-lists/modules.systemdlkm_blocklist.msm.{}".format(name),
        out = "{}/system_dlkm.modules.blocklist".format(stem),
    )

    hermetic_genrule(
        name = "{}_vendor_dlkm_modules_list_generated".format(stem),
        srcs = [],
        outs = ["modules.list.vendor_dlkm.{}".format(stem)],
        cmd = """
          touch "$@"
          for module in {mod_list}; do
            basename "$$module".ko >> "$@"
          done
        """.format(mod_list = " ".join(modules)),
    )

    avb_sign_boot_image(
        name = "{}_avb_sign_boot_image".format(stem),
        artifacts = "{}_gki_artifacts".format(base_kernel),
        avbtool = "//prebuilts/kernel-build-tools:avbtool",
        key = "@avb_test//:data/testkey_rsa4096.pem",
        props = [
            "com.android.build.boot.os_version:13",
            "com.android.build.boot.security_patch:2023-05-05",
        ],
        boot_partition_size = 0x6000000,
    )

    native.genrule(
        name = "{}_system_dlkm_image_file".format(stem),
        srcs = [":{}_system_dlkm".format(stem)],
        outs = ["{}_system_dlkm.img".format(stem)],
        cmd = "find $(SRCS) -name 'system_dlkm.ext4.img' | xargs cat > $@",
    )

    native.genrule(
        name = "{}_vendor_dlkm_image_file".format(stem),
        srcs = [":{}_vendor_dlkm".format(stem)],
        outs = ["{}_vendor_dlkm.img".format(stem)],
        cmd = "find $(SRCS) -name 'vendor_dlkm.img' | xargs cat > $@",
    )

    super_image(
        name = "{}_super_image".format(stem),
        system_dlkm_image = ":{}_system_dlkm_image_file".format(stem),
        vendor_dlkm_image = ":{}_vendor_dlkm_image_file".format(stem),
        super_img_size = 0x22000000,
    )

    unsparsed_image(
        name = "{}_unsparsed_image".format(stem),
        src = "{}_super_image".format(stem),
        out = "super_unsparsed.img",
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

    dist_data += [
        "{}_super_image".format(stem),
        "{}_unsparsed_image".format(stem),
        "{}_avb_sign_boot_image".format(stem),
        "{}_merge_msm_uapi_headers".format(stem),
        "{}_tar_kernel_headers".format(stem),
        "{}_vendor_boot".format(stem),
        "{}_system_dlkm".format(stem),
        "{}_vendor_dlkm".format(stem),
        "{}_initramfs".format(stem),
        "{}_base_kernel".format(stem),
        "{}_combined_config".format(stem),
        "{}_modules_install".format(stem),
        "{}_extra_bootconfig".format(stem),
        "{}_extra_cmdline".format(stem),
    ]

    vendor_dlkm_module_unprotected_list = get_unprotected_vendor_modules_list(stem)

    vendor_unprotected_dlkm = " ".join(vendor_dlkm_module_unprotected_list)

    if vendor_unprotected_dlkm:
        write_file(
            name = "{}_vendor_dlkm_module_unprotectedlist".format(stem),
            out = "{}/vendor_dlkm.modules.unprotectedlist".format(stem),
            content = [vendor_unprotected_dlkm, ""],
        )
        dist_data.extend(["{}_vendor_dlkm_module_unprotectedlist".format(stem)])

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

    define_dtc_dist(stem, name, variant)

    define_techpack_modules(stem, name, variant)

    define_extras(stem)

    export_init_boot_prebuilt(name, variant)

def define_android_build(
        name,
        configs,
        page_size,
        **kwargs):
    for (variant, options) in configs.items():
        define_single_android_build(
            name = name,
            variant = variant,
            page_size = page_size,
            **(options | kwargs)
        )

def define_typical_android_build(
        name,
        perf_config,
        consolidate_config,
        perf_kwargs = None,
        consolidate_kwargs = None,
        **kwargs):
    """Define a typical Android build target.

    Defines a typical Android build with two variants: one optimized for
    performance and another that has uses the debug(consolidate) kernel.

    Args:
      name: The name of this target.
      perf_config: The configuration to use when building the performance (GKI)
        build.
      consolidate_config: The configuration to use when building the
        consolidate (debug) build.
      perf_kwargs: Additional keyword arguments to pass to
        `define_single_android_build` when building the performance variant.
      consolidate_kwargs: Additional keyword arguments to pass to
        `define_single_android_build` when building the consolidate variant.
      **kwargs: Additional keyword arguments to pass to
        `define_single_android_build` for all variants.
    """

    if perf_kwargs == None:
        perf_kwargs = dict()
    if consolidate_kwargs == None:
        consolidate_kwargs = dict()

    # See b/370450569#comment34
    common_info = "{}_common_info".format(name)
    ddk_headers(
        name = common_info,
        kconfigs = [":kconfig.msm.generated"],
        defconfigs = [":{}_perf_defconfig".format(name)],
    )

    define_android_build(
        name,
        configs = {
            "perf": {
                "config_fragment": perf_config,
                "base_kernel": "//common:kernel_aarch64",
                "ddk_config_deps": [common_info],
            } | perf_kwargs,
            "consolidate": {
                "config_fragment": consolidate_config,
                "base_kernel": "//soc-repo:kernel_aarch64_consolidate",
                "ddk_config_deps": [common_info],
                "implicit_config_fragment": perf_config,
            } | consolidate_kwargs,
        },
        dtb_target = name,
        page_size = "4k",
        **kwargs
    )
