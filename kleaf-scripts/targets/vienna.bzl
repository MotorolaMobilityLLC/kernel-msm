load(":configs/vienna_consolidate.bzl", "vienna_consolidate_config")
load(":configs/vienna_perf.bzl", "vienna_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_abl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":target_variants.bzl", "la_variants")

target_name = "vienna"

def define_vienna():
    for variant in la_variants:
        define_typical_abl(target_name, variant)

    define_typical_android_build(
        name = "vienna",
        consolidate_config = vienna_consolidate_config,
        perf_config = vienna_perf_config,
        consolidate_kwargs = {
            "config_path": "configs/vienna_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/vienna_perf.bzl",
        },
    )
