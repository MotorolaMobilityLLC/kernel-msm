load("//build/kernel/kleaf:kernel.bzl", "kernel_module_group")
load(":configs/autogvm_consolidate.bzl", "autogvm_consolidate_config")
load(":configs/autogvm_perf.bzl", "autogvm_perf_config")
load(":kleaf-scripts/android_build.bzl", "define_typical_android_build")
load(":kleaf-scripts/image_opts.bzl", "boot_image_opts")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "autogvm"

def define_autogvm():
    define_typical_android_build(
        name = "autogvm",
        consolidate_config = autogvm_perf_config | autogvm_consolidate_config,
        perf_config = autogvm_perf_config,
    )
