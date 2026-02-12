load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load("//build:msm_kernel_extensions.bzl", "define_combined_vm_image", "define_extras", "get_dtb_list")
load(":kleaf-scripts/image_opts.bzl", "vm_image_opts")
load(":kleaf-scripts/msm_common.bzl", "get_out_dir")
load(":kleaf-scripts/msm_dtc.bzl", "define_dtc_dist")
load(":kleaf-scripts/qtvm_dtbo.bzl", "generate_and_sign_qtvm_dtbo")
load(":kleaf-scripts/vm_build.bzl", "define_vm_images_extraction")
load(":target_variants.bzl", "vm_types", "vm_variants")

target_name = "canoe-vms"

def define_canoe_vms(vm_image_opts = vm_image_opts()):
    base_target = "canoe-tuivm"
    for variant in vm_variants:
        base_tv = "{}_{}".format(base_target, variant)

        if variant == "debug-defconfig":
            base_kernel = "kernel_aarch64_qtvm_debug"
        else:
            base_kernel = "kernel_aarch64_qtvm"

        archive_targets = ["{}_unstripped_modules_tar".format(base_tv)]

        pkg_files(
            name = "{}_{}_dtbs".format(base_target, variant),
            srcs = ["{}_{}_dtb_build".format(base_target, variant)],
            strip_prefix = strip_prefix.files_only(),
        )

        pkg_files(
            name = "{}_{}_um_files".format(target_name, variant),
            srcs = archive_targets,
            strip_prefix = strip_prefix.files_only(),
        )

        # Produce combo outputs and extract vm-images directory for install
        define_combined_vm_image(target_name, variant, vm_image_opts.vm_size_ext4)
        vm_images_files = define_vm_images_extraction(target_name = target_name, variant = variant)
        generate_and_sign_qtvm_dtbo(
            name = "%s_%s_qtvm_dtbo" % (base_target, variant),
            dtbo_files = ["%s_%s_dtbs" % (base_target, variant)],
            mkdtimg = "//prebuilts/kernel-build-tools:mkdtimg",
            avbtool = "//prebuilts/kernel-build-tools:avbtool",
            avb_key = "@avb_test//:data/testkey_rsa4096.pem",
            out_name = "qtvm_dtbo.img",
            page_size = 4096,
            avb_partition_name = "qtvm_dtbo",
            avb_partition_size = 5242880,
            dtbos_target = "{}_{}_dtb_build".format(base_target, variant),
        )

        pkg_files(
            name = "{}_{}_qtvm_dtbo_pkgfiles".format(base_target, variant),
            srcs = ["{}_{}_qtvm_dtbo".format(base_target, variant)],
            strip_prefix = strip_prefix.files_only(),
        )

        pkg_install(
            name = "{}_{}_dist".format(target_name, variant),
            srcs = [
                base_tv + "_vm_dist_files",
                "{}_{}_um_files".format(target_name, variant),
                "{}_files".format(base_kernel),
                "{}_{}_dtbs".format(base_target, variant),
                "{}_{}_qtvm_dtbo_pkgfiles".format(base_target, variant),
                vm_images_files,
            ],
            destdir = "{}/dist".format(get_out_dir(target_name, variant)),
        )

        pkg_install(
            name = "{}_{}_host_dist".format(target_name, variant),
            srcs = [":{}_{}_vm_host_files".format(base_target, variant)],
            destdir = "{}/host".format(get_out_dir(target_name, variant)),
        )

        define_dtc_dist("{}_{}".format(target_name, variant), target_name, variant)
        define_extras(base_tv, kbuild_config = base_kernel, alias = "{}_{}".format(target_name, variant))
