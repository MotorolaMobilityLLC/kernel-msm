load("//build/kernel/kleaf:kernel.bzl", "kernel_abi", "kernel_module_group")
load(":configs/bengal_consolidate.bzl", "bengal_consolidate_config")
load(":configs/bengal_perf.bzl", "bengal_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "bengal"

def define_bengal():
    define_typical_android_build(
        name = "bengal",
        consolidate_config = bengal_consolidate_config,
        perf_config = bengal_perf_config,
        consolidate_kwargs = {
            "config_path": "configs/bengal_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/bengal_perf.bzl",
        },
    )

    kernel_abi(
        name = "bengal_perf_abi",
        kernel_build = "//common:kernel_aarch64",
        kernel_modules = [
            ":bengal_perf_all_modules",
        ],
    )
