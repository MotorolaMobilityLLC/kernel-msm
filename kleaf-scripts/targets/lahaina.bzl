load("//build/kernel/kleaf:kernel.bzl", "kernel_module_group")
load(":configs/lahaina_consolidate.bzl", "lahaina_consolidate_config")
load(":configs/lahaina_perf.bzl", "lahaina_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "lahaina"

def define_lahaina():
    define_typical_android_build(
        name = "lahaina",
        consolidate_config = lahaina_perf_config | lahaina_consolidate_config,
        perf_config = lahaina_perf_config,
    )
