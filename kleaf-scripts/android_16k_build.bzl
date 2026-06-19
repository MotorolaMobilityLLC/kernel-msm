load(":kleaf-scripts/android_build.bzl", "define_android_build")

def define_16k_abl_alias(
        msm_target,
        variant):
    target = msm_target.replace("_", "-") + "16k" + "_" + variant.replace("_", "-")
    native.alias(
        name = "{}_abl".format(target),
        actual = "{}_abl".format(msm_target.replace("_", "-") + "_" + variant.replace("_", "-")),
    )

    native.alias(
        name = "{}_abl_dist".format(target),
        actual = "{}_abl_dist".format(msm_target.replace("_", "-") + "_" + variant.replace("_", "-")),
    )

def define_16k_alias(
        msm_target):
    native.alias(
        name = "modules-lists/modules.list.msm.{}".format(msm_target + "16k"),
        actual = "modules-lists/modules.list.msm.{}".format(msm_target),
    )

    native.alias(
        name = "modules-lists/modules.systemdlkm_blocklist.msm.{}".format(msm_target + "16k"),
        actual = "modules-lists/modules.systemdlkm_blocklist.msm.{}".format(msm_target),
    )

    native.alias(
        name = "modules-lists/modules.vendor_blocklist.msm.{}".format(msm_target + "16k"),
        actual = "modules-lists/modules.vendor_blocklist.msm.{}".format(msm_target),
    )

def define_16k_dt_alias(msm_target, variant):
    native.alias(
        name = "{}16k_{}_dtb_image".format(msm_target, variant),
        actual = "{}_{}_dtb_image".format(msm_target, variant),
    )

    native.alias(
        name = "{}16k_{}_dtbo_image".format(msm_target, variant),
        actual = "{}_{}_dtbo_image".format(msm_target, variant),
    )

def define_typical_16k_android_build(
        name,
        perf_config,
        consolidate_config,
        perf_kwargs = None,
        consolidate_kwargs = None,
        consolidate_build_img_opts = None,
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
        `define_typical_16k_android_build` when building the performance variant.
      consolidate_kwargs: Additional keyword arguments to pass to
        `define_typical_16k_android_build` when building the consolidate variant.
      **kwargs: Additional keyword arguments to pass to
        `define_typical_16k_android_build` for all variants.
    """

    if perf_kwargs == None:
        perf_kwargs = dict()
    if consolidate_kwargs == None:
        consolidate_kwargs = dict()

    define_android_build(
        name,
        configs = {
            "perf": {
                "config_fragment": perf_config,
                "base_kernel": "//common:kernel_aarch64_16k",
            } | perf_kwargs,
            "consolidate": {
                "config_fragment": consolidate_config,
                "base_kernel": "//soc-repo:kernel_aarch64_consolidate_16k",
            } | consolidate_kwargs,
        },
        dtb_target = name,
        page_size = "16k",
        **kwargs
    )
