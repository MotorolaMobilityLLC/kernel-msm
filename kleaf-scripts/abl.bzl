load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load(":kleaf-scripts/msm_common.bzl", "get_out_dir")

def define_abl_dist(target, msm_target, variant):
    """Creates ABL distribution target

    Args:
      target: name of main Bazel target (e.g. `kalama_gki`)
    """

    pkg_files(
        name = target + "_abl_files",
        srcs = ["//bootable/bootloader/edk2:{}_abl".format(target)],
        strip_prefix = strip_prefix.files_only(),
        visibility = ["//visibility:private"],
    )

    pkg_install(
        name = "{}_abl_dist".format(target),
        srcs = [":{}_abl_files".format(target)],
        destdir = "out/{}/dist".format(target),
    )
