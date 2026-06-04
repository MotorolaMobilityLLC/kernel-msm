load("//build/kernel/kleaf:kernel.bzl", "kernel_abi", "kernel_module_group")
load(":configs/hamoa_consolidate.bzl", "hamoa_consolidate_config")
load(":configs/hamoa_perf.bzl", "hamoa_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "hamoa"

def define_hamoa():
    define_typical_android_build(
        name = "hamoa",
        consolidate_config = hamoa_consolidate_config,
        perf_config = hamoa_perf_config,
        consolidate_kwargs = {
            "config_path": "configs/hamoa_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/hamoa_perf.bzl",
        },
    )

    kernel_abi(
        name = "hamoa_perf_abi",
        kernel_build = "//common:kernel_aarch64",
        kernel_modules = [
            ":hamoa_perf_all_modules",
        ],
    )

    native.exports_files(["modules-lists/modules.list.msm.x1p42100"])
