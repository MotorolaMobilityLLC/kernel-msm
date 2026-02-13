load("@rules_pkg//pkg:install.bzl", "pkg_install")
load("@rules_pkg//pkg:mappings.bzl", "pkg_attributes", "pkg_files", "strip_prefix")
load("//build:msm_kernel_extensions.bzl", "define_combined_vm_image", "define_extras")
load("//soc-repo:kleaf-scripts/msm_common.bzl", "get_actual_kernel", "get_out_dir")
load(":configs/art_tuivm.bzl", "art_tuivm_config")
load(":configs/art_tuivm_debug.bzl", "art_tuivm_debug_config")
load(":kleaf-scripts/dtbs.bzl", "define_qcom_dtbs")
load(":kleaf-scripts/image_opts.bzl", "vm_image_opts")
load(":kleaf-scripts/msm_dtc.bzl", "define_dtc_dist")
load(":kleaf-scripts/vm_build.bzl", "define_typical_vm_build", "define_vm_images_extraction")
load(":target_variants.bzl", "vm_variants")

vm_target = "art-vms"
psuedo_target = "art-tuivm"

def define_art_vms():
    opts = vm_image_opts()
    for variant in vm_variants:
        base_kernel = get_actual_kernel("{}_{}_base_kernel".format(psuedo_target, variant))
        name = "{}_{}".format(vm_target, variant)
        define_combined_vm_image(vm_target, variant, opts.vm_size_ext4)
        vm_images_files = define_vm_images_extraction(target_name = vm_target, variant = variant)
        define_qcom_dtbs(
            stem = name,
            target = vm_target,
        )
        vm_dtbs = ["//qcom/opensource/devicetree:{}_dt_files".format(vm_target)]

        native.genrule(
            name = "{}_qtvm_dtbo".format(name),
            srcs = [":{}_dtbo_image".format(name)],
            outs = ["{}/qtvm_dtbo.img".format(name)],
            tools = [
                "//prebuilts/kernel-build-tools:avbtool",
                "@avb_test//:data/testkey_rsa4096.pem",
            ],
            cmd = """
set -e
mkdir -p $(RULEDIR)/{name}
cp $(SRCS) $(OUTS)
$(location //prebuilts/kernel-build-tools:avbtool) add_hash_footer \\
  --image $(OUTS) \\
  --partition_name qtvm_dtbo \\
  --partition_size 5242880 \\
  --key $(location @avb_test//:data/testkey_rsa4096.pem)
""".format(name = name),
        )
        pkg_files(
            name = name + "_vm_dist_files",
            srcs = [
                "{}_qtvm_dtbo".format(name),
                "{}_dtb_image".format(name),
                ":{}_{}_unstripped_modules_tar".format(psuedo_target, variant),
                "{}_files".format(base_kernel),
                "{}_{}_combined_config".format(psuedo_target, variant),
                "{}_{}_merge_msm_uapi_headers".format(psuedo_target, variant),
            ],
            strip_prefix = strip_prefix.files_only(),
            visibility = ["//visibility:private"],
            attributes = pkg_attributes(mode = "0755"),
        )
        pkg_install(
            name = "{}_dist".format(name),
            srcs = [
                       ":{}_vm_dist_files".format(name),
                   ] + vm_dtbs +
                   [":{}_{}_m_files".format(psuedo_target, variant)] +
                   ["{}_dist_extra_files".format(base_kernel)] +
                   ["{}_{}_vm_images_files".format(psuedo_target, variant)],
            destdir = "out/msm-kernel-{}/dist".format(name),
        )
        pkg_install(
            name = "{}_{}_host_dist".format(vm_target, variant),
            srcs = [":{}_{}_vm_host_files".format(psuedo_target, variant)],
            destdir = "{}/host".format(get_out_dir(vm_target, variant)),
        )
        define_dtc_dist("{}_{}".format(vm_target, variant), vm_target, variant)
        define_extras("{}_{}".format(psuedo_target, variant), alias = "{}_{}".format(vm_target, variant))
