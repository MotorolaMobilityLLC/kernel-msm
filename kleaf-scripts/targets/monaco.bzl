load("//build/kernel/kleaf:kernel.bzl", "kernel_abi", "kernel_module_group")
load(":configs/monaco_consolidate.bzl", "monaco_consolidate_config")
load(":configs/monaco_perf.bzl", "monaco_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "monaco"

def define_monaco():
    define_typical_android_build(
        name = "monaco",
        consolidate_config = monaco_consolidate_config,
        perf_config = monaco_perf_config,
        consolidate_kwargs = {
            "config_path": "configs/monaco_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/monaco_perf.bzl",
        },
    )

    kernel_abi(
        name = "monaco_perf_abi",
        kernel_build = "//common:kernel_aarch64",
        kernel_modules = [
            ":monaco_perf_all_modules",
        ],
    )
