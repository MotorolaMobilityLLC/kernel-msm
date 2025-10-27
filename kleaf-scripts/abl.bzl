load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load("//build:msm_kernel_extensions.bzl", "get_signed_abl")
load(":kleaf-scripts/msm_common.bzl", "get_out_dir")

def define_abl_dist(stem, msm_target, variant):
    """Creates ABL distribution target
    Args
      stem: target_variant (e.g. `canoe_perf`)
    """
    pkg_files(
        name = stem + "_abl_files",
        srcs = [
            "//bootable/bootloader/edk2:{}_abl_unpacked".format(stem),
            "//bootable/bootloader/edk2:{}_copy_abl".format(stem),
        ] + get_signed_abl(stem),
        visibility = ["//visibility:public"],
    )

    pkg_install(
        name = "{}_abl_dist".format(stem),
        srcs = [":{}_abl_files".format(stem)],
        destdir = "{}/dist".format(get_out_dir(msm_target, variant)),
    )
