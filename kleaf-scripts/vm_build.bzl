load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_attributes", "pkg_files", "strip_prefix")
load(
    "//build:msm_kernel_extensions.bzl",
    "define_extras",
    "get_dtb_list",
    "get_dtbo_list",
)
load("//build/kernel/kleaf:hermetic_tools.bzl", "hermetic_genrule")
load(
    "//build/kernel/kleaf:kernel.bzl",
    "ddk_headers",
    "kernel_unstripped_modules_archive",
    "merged_kernel_uapi_headers",
)
load(":kleaf-scripts/dtbs.bzl", "define_qcom_dtbs")
load(":kleaf-scripts/image_opts.bzl", "vm_image_opts")
load(":qcom_modules.bzl", "registry")

def define_make_vm_dtb_img(target, dtb_list, page_size):
    compiled_dtbs = ["//soc-repo:{}_dtb_build/{}".format(target, t) for t in dtb_list]
    dtb_cmd = "compiled_dtb_list=\"{}\"\n".format(" ".join(["$(location {})".format(d) for d in compiled_dtbs]))
    dtb_cmd += """
      set +x
      $(location //prebuilts/kernel-build-tools:mkdtboimg) \\
        create "$@" --page_size={page_size} $${{compiled_dtb_list}}
      set -x
    """.format(page_size = page_size)

    hermetic_genrule(
        name = "{}_vm_dtb_img".format(target),
        srcs = compiled_dtbs,
        outs = ["{}-dtb.img".format(target)],
        tools = ["//prebuilts/kernel-build-tools:mkdtboimg"],
        cmd = dtb_cmd,
    )

    pkg_files(
        name = target + "_vm_dtb_files",
        srcs = [
            "{}-dtb.img".format(target),
        ] + compiled_dtbs,
        strip_prefix = strip_prefix.from_pkg(),
        visibility = ["//visibility:private"],
    )

def define_single_vm_build(
        name,
        config_fragment,
        base_kernel,
        dtb_target = None,
        ddk_config_deps = None,
        implicit_config_fragment = None,
        config_path = None):
    modules = registry.define_modules(
        name,
        config_fragment,
        base_kernel,
        ddk_config_deps = ddk_config_deps,
        implicit_config_fragment = implicit_config_fragment,
        config_path = config_path,
    )

    if dtb_target:
        define_qcom_dtbs(
            stem = name,
            target = dtb_target,
            page_size = "4k",
            defconfig = "//soc-repo:arch/arm64/configs/generic_vm_defconfig",
        )

    hermetic_genrule(
        name = name + "_modules_metadata_files_group",
        srcs = ["{}_modules_install".format(name)],
        outs = [
            "{}/modules.dep".format(name),
        ],
        cmd = """
          modules_dep_file=$$(echo '$(locations :{modules_install_target})' | \
                            tr ' ' '\n' | \
                            grep 'modules.dep$$')
          cp "$$modules_dep_file" $(location {name}/modules.dep)
        """.format(
            modules_install_target = "{}_modules_install".format(name),
            name = name,
        ),
    )

    pkg_files(
        name = name + "_m_files",
        srcs = [
            ":{}_modules_metadata_files_group".format(name),
            ":{}_signed_modules_files".format(name),
        ],
        strip_prefix = strip_prefix.files_only(),
    )

    hermetic_genrule(
        name = "{}_merge_msm_uapi_headers".format(name),
        srcs = [
            # do not sort
            ":{}_merged_kernel_uapi_headers".format(name),
            "msm_uapi_headers",
        ],
        outs = ["{}_kernel-uapi-headers.tar.gz".format(name)],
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
        name = "{}_merged_kernel_uapi_headers".format(name),
        kernel_build = base_kernel,
    )

    kernel_unstripped_modules_archive(
        name = "{}_unstripped_modules_tar".format(name),
        kernel_build = base_kernel,
        kernel_modules = [":{}/{}".format(name, module) for module in modules],
    )

    pkg_files(
        name = name + "_vm_host_files",
        srcs = [
            ":gen-headers_install.sh",
            ":unifdef",
        ],
        strip_prefix = strip_prefix.files_only(),
        attributes = pkg_attributes(mode = "0755"),
        visibility = ["//visibility:private"],
    )

    pkg_install(
        name = "{}_host_dist".format(name),
        srcs = [":{}_vm_host_files".format(name)],
        destdir = "out/msm-kernel-{}/host".format(name),
    )

    pkg_files(
        name = name + "_signed_modules_files",
        srcs = [
            ":{}_signed_modules".format(name),
        ],
        strip_prefix = strip_prefix.files_only(),
        visibility = ["//visibility:private"],
    )

    # Collect DTBO outputs from the dtb_build for this VM target and expose them for dist.
    # Only do this when a valid dtb_target is provided (e.g. art-tuivm, art-oemvm).
    # We only include DTBOs (overlays) here to avoid conflicts and large DTB sets.
    if dtb_target:
        dtbo_names = get_dtbo_list(dtb_target)
        dtbo_files = ["//soc-repo:{}_dtb_build/{}".format(name, f) for f in dtbo_names]
    else:
        dtbo_files = []

    if dtbo_files:
        pkg_files(
            name = name + "_dtbo_files",
            srcs = dtbo_files,
            strip_prefix = strip_prefix.files_only(),
            visibility = ["//visibility:private"],
        )

    vm_srcs = [
        ":{}_m_files".format(name),
        ":{}_dtb_build/.config".format(name),
        ":{}_merge_msm_uapi_headers".format(name),
        ":signing_key",
        ":verity_key",
    ]
    if dtbo_files:
        vm_srcs.append(":" + name + "_dtbo_files")

    pkg_files(
        name = name + "_vm_dist_files",
        srcs = vm_srcs,
        strip_prefix = strip_prefix.files_only(),
        visibility = ["//visibility:private"],
    )

    # Restore standalone dist rule
    pkg_install(
        name = "{}_dist".format(name),
        srcs = [":{}_vm_dist_files".format(name)],
        destdir = "out/msm-kernel-{}/dist".format(name),
    )
    pkg_files(
        name = name + "_um_files",
        srcs = [
            "{}_unstripped_modules_tar".format(name),
        ],
        strip_prefix = strip_prefix.from_pkg(),
        visibility = ["//visibility:private"],
    )

def define_vm_build(
        name,
        configs,
        **kwargs):
    for (variant, options) in configs.items():
        define_single_vm_build(
            name = "{}_{}".format(name, variant),
            **(options | kwargs)
        )
        dtb_list = get_dtb_list(name.replace("_", "-"))
        dtbo_list = get_dtbo_list(name.replace("_", "-"))
        vm_opts = vm_image_opts()

        #use only dtbs related to the variant for dtb image creation
        if "canoe" in name or "art" in name:
            dtb_list = dtbo_list

        if "tuivm" in name:
            seg_dtb_list = [dtb for dtb in dtb_list if "-vm-" in dtb]
        elif "oemvm" in name:
            seg_dtb_list = [dtb for dtb in dtb_list if "-oemvm-" in dtb]
        define_make_vm_dtb_img(name + "_" + variant, seg_dtb_list, vm_opts.dummy_img_size)
        k_config = "kernel_aarch64_qtvm"
        if "debug" in variant:
            k_config = "kernel_aarch64_qtvm_debug"

        define_extras(name + "_" + variant, kbuild_config = k_config, flavor = "vm")

def define_typical_vm_build(
        name,
        config,
        debug_config,
        config_kwargs = None,
        debug_kwargs = None,
        **kwargs):
    if config_kwargs == None:
        config_kwargs = dict()
    if debug_kwargs == None:
        debug_kwargs = dict()

    # See b/370450569#comment34
    common_info = "{}_common_info".format(name)
    ddk_headers(
        name = common_info,
        kconfigs = [":kconfig.msm.generated"],
        defconfigs = [":{}_defconfig_defconfig".format(name)],
    )

    define_vm_build(
        name = name,
        configs = {
            "debug-defconfig": {
                "config_fragment": debug_config,
                "base_kernel": "//soc-repo:kernel_aarch64_qtvm_debug",
                "ddk_config_deps": [common_info],
                "implicit_config_fragment": config,
            } | debug_kwargs,
            "defconfig": {
                "config_fragment": config,
                "base_kernel": "//soc-repo:kernel_aarch64_qtvm",
                "ddk_config_deps": [common_info],
            } | config_kwargs,
        },
        **kwargs
    )
