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

def _extract_tar_impl(ctx):
    out_dir = ctx.actions.declare_directory(ctx.attr.name + "_dir")

    # tar should be available in the environment
    # Use --strip-components=1 to strip the top-level directory (vm-images/) from the tarball
    # so we can control the destination directory name via pkg_files renames.
    ctx.actions.run_shell(
        inputs = ctx.files.srcs,
        outputs = [out_dir],
        command = "mkdir -p {0} && tar -xf {1} -C {0} --strip-components=1".format(out_dir.path, ctx.files.srcs[0].path),
        mnemonic = "ExtractTar",
    )
    return [DefaultInfo(files = depset([out_dir]))]

extract_tar = rule(
    implementation = _extract_tar_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = True),
    },
)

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
        visibility = ["//visibility:private"],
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

    pkg_files(
        name = name + "_vm_dist_files",
        srcs = [
            ":{}_m_files".format(name),
            ":{}_dtb_build/.config".format(name),
            ":{}_vm_dtb_files".format(name),
            ":{}_merge_msm_uapi_headers".format(name),
            ":signing_key",
            ":verity_key",
        ],
        strip_prefix = strip_prefix.files_only(),
        visibility = ["//visibility:private"],
    )

    # Restore standalone dist rule
    pkg_install(
        name = "{}_dist".format(name),
        srcs = [
            ":{}_vm_dist_files".format(name),
            "{}_files".format(base_kernel),
            "{}_dist_extra_files".format(base_kernel),
        ],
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

        # Automatically install vm-images directory for single VM target (extract <target_variant>_vm_images.tar.gz into dist)
        define_vm_images_extraction(target_variant = name + "_" + variant, install = True)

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

def define_vm_images_extraction(target_name = None, variant = None, target_variant = None, install = False):
    if target_variant:
        extract_tar(
            name = "{}_vm_images_extracted".format(target_variant),
            srcs = [":{}_vm_images".format(target_variant)],
        )

        files_name = "{}_vm_images_dir_files".format(target_variant)
        pkg_files(
            name = files_name,
            srcs = [":{}_vm_images_extracted".format(target_variant)],
            renames = {
                ":{}_vm_images_extracted".format(target_variant): "vm-images",
            },
            visibility = ["//visibility:private"],
        )

        if install:
            pkg_install(
                name = "{}_vm_images_dir_dist".format(target_variant),
                srcs = [":{}".format(files_name)],
                destdir = "out/msm-kernel-{}/dist".format(target_variant),
            )
        return ":{}".format(files_name)

    if target_name and variant:
        native.genrule(
            name = "{}_{}_vm_images_tarball".format(target_name, variant),
            srcs = [":{}_{}_combo".format(target_name, variant)],
            outs = ["{}_{}_vm_images.tar.gz".format(target_name, variant)],
            cmd = """
                for f in $(locations :{0}_{1}_combo); do
                    if [[ "$$f" == *".tar.gz" ]]; then
                        cp $$f $@
                        break
                    fi
                done
            """.format(target_name, variant),
        )

        extract_tar(
            name = "{}_{}_vm_images_extracted".format(target_name, variant),
            srcs = [":{}_{}_vm_images_tarball".format(target_name, variant)],
        )

        pkg_files(
            name = "{}_{}_vm_images_files".format(target_name, variant),
            srcs = [":{}_{}_vm_images_extracted".format(target_name, variant)],
            renames = {
                ":{}_{}_vm_images_extracted".format(target_name, variant): "vm-images",
            },
            visibility = ["//visibility:private"],
        )
        return ":{}_{}_vm_images_files".format(target_name, variant)

    fail("define_vm_images_extraction requires either (target_name, variant) or target_variant")
