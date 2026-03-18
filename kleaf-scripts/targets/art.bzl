load("//build:msm_kernel_extensions.bzl", "define_bootsys_image")
load("//build/kernel/kleaf:kernel.bzl", "kernel_module_group")
load(":configs/art_consolidate.bzl", "art_consolidate_config")
load(":configs/art_perf.bzl", "art_perf_config")
load(":configs/art_tuivm.bzl", "art_tuivm_config")
load(":configs/art_tuivm_debug.bzl", "art_tuivm_debug_config")
load(":configs/ext_config/moto_perf_config.bzl", "moto_perf_config")
load(":configs/ext_config/moto_consolidate_config.bzl", "moto_consolidate_config")
load(":kleaf-scripts/android_16k_build.bzl", "define_16k_abl_alias", "define_16k_alias", "define_typical_16k_android_build")
load(":kleaf-scripts/android_build.bzl", "define_typical_abl", "define_typical_android_build")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build")
load(":target_variants.bzl", "la_variants")

target_name = "art"

def define_art():
    for variant in la_variants:
        define_typical_abl(target_name, variant)
        define_16k_abl_alias(target_name, variant)

    build_perf_config = art_perf_config | moto_perf_config
    build_consolidate_config = art_consolidate_config | moto_consolidate_config

    define_typical_android_build(
        name = "art",
        #consolidate_config = art_consolidate_config,
        #perf_config = art_perf_config,
        consolidate_config = build_consolidate_config,
        perf_config = build_perf_config,
        consolidate_kwargs = {
            "config_path": "configs/art_consolidate.bzl",
        },
        perf_kwargs = {
            "config_path": "configs/art_perf.bzl",
        },
    )

    define_16k_alias(target_name)

    build_consolidate16k_config = art_perf_config | art_consolidate_config | moto_consolidate_config
    define_typical_16k_android_build(
        name = "art16k",
        #consolidate_config = art_perf_config | art_consolidate_config,
        #perf_config = art_perf_config,
        consolidate_config = build_consolidate16k_config,
        perf_config = build_perf_config,
    )

def define_art_tuivm():
    define_typical_vm_build(
        name = "art-tuivm",
        config = art_tuivm_config,
        debug_config = art_tuivm_debug_config,
        dtb_target = "art-tuivm",
        config_kwargs = {
            "config_path": "configs/art_tuivm.bzl",
        },
        debug_kwargs = {
            "config_path": "configs/art_tuivm_debug.bzl",
        },
    )

def define_art_oemvm():
    define_typical_vm_build(
        name = "art-oemvm",
        config = art_tuivm_config,
        debug_config = art_tuivm_debug_config,
        dtb_target = "art-oemvm",
    )
