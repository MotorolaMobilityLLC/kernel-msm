load("//build/kernel/kleaf:kernel.bzl", "ddk_module")
load("//build/bazel_common_rules/dist:dist.bzl", "copy_to_dist_dir")
load(":moto_product.bzl", "build_target", "build_variant")
load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")

# List of targets that support 16K page size compilation
SUPPORTED_16K_TARGETS = ["art"]


def split_lable(lable):
    parts = lable.split(":")
    return parts[0], parts[1]


def _define_single_moto_module(
    target_name,
    variant_name,
    name,
    srcs,
    hdrs,
    deps,
    deps_ext,
    includes,
    conditional_srcs,
    linux_includes,
    out,
    local_defines,
    copts):

    module_name = "{}_{}_{}".format(target_name, variant_name, name)
    module_dist_data = ":{}".format(module_name)

    if out == None:
        out = name + ".ko"

    module_all_deps = []

    if deps:
        for dep in deps:
            module_all_deps.append(dep)
    if deps_ext:
        for dep in deps_ext:
            dep_package, dep_target_name = split_lable(dep)
            if dep_package == "//soc-repo":
                module_all_deps.append("{}:{}_{}/{}".format(dep_package, target_name, variant_name, dep_target_name))
            else:
                module_all_deps.append("{}:{}_{}_{}".format(dep_package, target_name, variant_name, dep_target_name))
    module_all_deps.append("//soc-repo:{}_{}_config".format(target_name, variant_name,))

    local_copts = []
    if copts:
        local_copts.extend(copts)
    local_copts.append("-Wno-error=missing-prototypes")

    ddk_module(
        name = module_name,
        srcs = srcs,
        out = "{}".format(out),
        local_defines = local_defines,
        includes = includes,
        conditional_srcs = conditional_srcs,
        linux_includes = linux_includes,
        hdrs = hdrs,
        copts = local_copts,
        deps = ["//soc-repo:all_headers"] + ["//motorola/kernel/modules:moto_modules_ddk_headers"] + module_all_deps,
        kernel_build = "//soc-repo:{}_{}_base_kernel".format(target_name, variant_name),
        visibility = ["//visibility:public"]
    )

    pkg_files(
        name =  "{}_{}_{}".format(target_name, variant_name, name) + "_dist_files",
        srcs = [ module_dist_data, ],
        visibility = ["//visibility:private"],
        strip_prefix = strip_prefix.files_only(),
    )

    pkg_install(
        name = "{}_{}_{}_dist".format(target_name, variant_name, name),
        srcs = [":{}_{}_{}_dist_files".format(target_name, variant_name, name)],
        destdir = "out/target/product/{}/dlkm/lib/modules/".format(target_name),
    )


def moto_ddk_module(
    name,
    srcs = None,
    hdrs = None,
    deps = None,
    deps_ext = None,
    includes = None,
    conditional_srcs = {},
    linux_includes = None,
    out = None,
    local_defines = None,
    copts = None):

    # 1. Define standard 4K target
    _define_single_moto_module(
        target_name = build_target,
        variant_name = build_variant,
        name = name,
        srcs = srcs,
        hdrs = hdrs,
        deps = deps,
        deps_ext = deps_ext,
        includes = includes,
        conditional_srcs = conditional_srcs,
        linux_includes = linux_includes,
        out = out,
        local_defines = local_defines,
        copts = copts,
    )

    # 2. Define 16K target if the build target supports it
    if build_target in SUPPORTED_16K_TARGETS:
        _define_single_moto_module(
            target_name = build_target + "16k",
            variant_name = build_variant,
            name = name,
            srcs = srcs,
            hdrs = hdrs,
            deps = deps,
            deps_ext = deps_ext,
            includes = includes,
            conditional_srcs = conditional_srcs,
            linux_includes = linux_includes,
            out = out,
            local_defines = local_defines,
            copts = copts,
        )
