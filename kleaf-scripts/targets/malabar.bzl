load("//build/kernel/kleaf:kernel.bzl", "kernel_module_group")
load(":configs/malabar_consolidate.bzl", "malabar_consolidate_config")
load(":configs/malabar_perf.bzl", "malabar_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "malabar"

def define_malabar():
    define_typical_android_build(
        name = "malabar",
        consolidate_config = malabar_perf_config | malabar_consolidate_config,
        perf_config = malabar_perf_config,
    )
