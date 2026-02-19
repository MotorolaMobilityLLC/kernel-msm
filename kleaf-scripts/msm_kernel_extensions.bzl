load("@bazel_skylib//rules:common_settings.bzl", "bool_flag")
load("//soc-repo/arch/arm64/boot/dts/vendor:qcom/platform_map.bzl", _get_dtb_list = "get_dtb_list", _get_dtbo_list = "get_dtbo_list")

def define_top_level_rules():
    for skippable in ["abl", "dtc", "abi"]:
        bool_flag(name = "skip_{}".format(skippable), build_setting_default = False)

        native.config_setting(
            name = "skip_{}_setting".format(skippable),
            flag_values = {":skip_{}".format(skippable): "1"},
        )

        native.config_setting(
            name = "include_{}_setting".format(skippable),
            flag_values = {":skip_{}".format(skippable): "0"},
        )

def define_combined_vm_image(target, variant, vm_size_ext4):
    # Create dummy outputs when prebuilts are not available
    native.genrule(
        name = "{}_{}_combo".format(target, variant),
        outs = [
            "{}_{}/vm-bootsys.img".format(target, variant),
            "{}_{}/vm-bootsys_unsparsed.img".format(target, variant),
            "{}_{}/vm-images.tar.gz".format(target, variant),
        ],
        cmd = """
            # Create directory structure and empty placeholder files
            mkdir -p {}_{}
            touch $(location {}_{}/vm-bootsys.img)
            touch $(location {}_{}/vm-bootsys_unsparsed.img)

            # Create empty tarball with vm-images directory
            mkdir -p scratch/vm-images
            tar -czf $(location {}_{}/vm-images.tar.gz) -C scratch vm-images
            rm -rf scratch
        """.format(target, variant, target, variant, target, variant, target, variant),
    )

def define_bootsys_image(target, variant, vm_size_ext4, vm_type):
    # Create dummy bootsys image when prebuilts are not available
    native.genrule(
        name = "{}_{}_combo".format(target, variant),
        outs = [
            "{}_{}/vm-bootsys.img".format(target, variant),
            "{}_{}/vm-bootsys_unsparsed.img".format(target, variant),
            "{}_{}/vm-images.tar.gz".format(target, variant),
        ],
        cmd = """
            # Create directory structure and empty placeholder files
            mkdir -p {}_{}
            touch $(location {}_{}/vm-bootsys.img)
            touch $(location {}_{}/vm-bootsys_unsparsed.img)

            # Create empty tarball with vm-images directory
            mkdir -p scratch/vm-images
            tar -czf $(location {}_{}/vm-images.tar.gz) -C scratch vm-images
            rm -rf scratch
        """.format(target, variant, target, variant, target, variant, target, variant),
    )

def export_init_boot_prebuilt(target, variant):
    return

def define_extras(target, kbuild_config, flavor = None, alias = None):
    return

def get_build_config_fragments(target):
    return []

def get_dtb_list(target):
    return _get_dtb_list(target)

def get_dtbo_list(target):
    return _get_dtbo_list(target)

def get_dtstree(target):
    return "//soc-repo/arch/arm64/boot/dts/vendor:msm_dt"

def get_vendor_ramdisk_binaries(target, flavor = None):
    return None

def get_signed_abl(stem):
    return []
