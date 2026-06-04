load("//build/kernel/kleaf:kernel.bzl", "kernel_abi", "kernel_module_group")
load(":configs/pikachu_consolidate.bzl", "pikachu_consolidate_config")
load(":configs/pikachu_perf.bzl", "pikachu_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "pikachu"

def define_pikachu():
    define_typical_android_build(
        name = "pikachu",
        consolidate_config = pikachu_consolidate_config,
        perf_config = pikachu_perf_config,
        consolidate_kwargs = {
            "config_path": "configs/pikachu_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/pikachu_perf.bzl",
        },
    )

    kernel_abi(
        name = "pikachu_perf_abi",
        kernel_build = "//common:kernel_aarch64",
        kernel_modules = [
            ":pikachu_perf_all_modules",
        ],
    )
