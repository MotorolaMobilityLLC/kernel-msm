load("@rules_pkg//pkg:install.bzl", "pkg_install")
load(
    "@rules_pkg//pkg:mappings.bzl",
    "pkg_attributes",
    "pkg_filegroup",
    "pkg_files",
)
load(":kleaf-scripts/msm_common.bzl", "get_out_dir")

def define_dtc_dist(target, msm_target, variant):
    """Create installable layout for dtc + tools without a tarball."""

    # Your existing labels
    dtc_bin_targets = [
        "@dtc//:dtc",
        "@dtc//:fdtget",
        "@dtc//:fdtput",
        "@dtc//:fdtdump",
        "@dtc//:fdtoverlay",
        "@dtc//:fdtoverlaymerge",
    ]
    dtc_lib_targets = [
        "@dtc//:dtc_gen",
        "@dtc//:libfdt",
    ]
    dtc_inc_targets = [
        "@dtc//:libfdt/fdt.h",
        "@dtc//:libfdt/libfdt.h",
        "@dtc//:libfdt/libfdt_env.h",
    ]

    native.filegroup(
        name = "{}_dtc_all_srcs".format(target),
        srcs = dtc_bin_targets + dtc_lib_targets + dtc_inc_targets,
        visibility = ["//visibility:private"],
    )

    pkg_files(
        name = "{}_dtc_bin_pkg".format(target),
        srcs = dtc_bin_targets,
        prefix = "bin",
        attributes = pkg_attributes(mode = "0755"),
        visibility = ["//visibility:private"],
    )

    pkg_files(
        name = "{}_dtc_lib_pkg".format(target),
        srcs = dtc_lib_targets,
        prefix = "lib",
        attributes = pkg_attributes(mode = "0755"),
        visibility = ["//visibility:private"],
    )

    pkg_files(
        name = "{}_dtc_include_pkg".format(target),
        srcs = dtc_inc_targets,
        prefix = "include",
        attributes = pkg_attributes(mode = "0644"),
        visibility = ["//visibility:private"],
    )

    pkg_filegroup(
        name = "{}_dtc_tree".format(target),
        srcs = [
            ":{}_dtc_bin_pkg".format(target),
            ":{}_dtc_lib_pkg".format(target),
            ":{}_dtc_include_pkg".format(target),
        ],
        visibility = ["//visibility:private"],
    )

    pkg_install(
        name = "{}_dtc_dist".format(target),
        srcs = [":{}_dtc_tree".format(target)],
        destdir = "{}/host".format(get_out_dir(msm_target, variant)),
    )
