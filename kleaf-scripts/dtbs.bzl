load("@bazel_skylib//rules:write_file.bzl", "write_file")
load("//build/kernel/kleaf:kernel.bzl", "dtb_image", "dtbo_image")
load("//soc-repo/arch/arm64/boot/dts/vendor:qcom/platform_map.bzl", "get_dtbo_ids", "get_dtbo_list")
load(":kleaf-scripts/techpack_dtbs.bzl", "define_techpack_dtbs")

def define_qcom_dtbs(
        stem,
        target):
    """Build the dtbs/dtbos for a target/variant.

    Args:
        stem: The name of the rule
        target: The name of the dtb/dtbo rule from devicetree
    """
    dtbo_list = get_dtbo_list(target)
    dtbo_ids = get_dtbo_ids(target)

    config_content = []
    config_content.append("  page_size=4096")
    for dtbo_name, dtbo_id in zip(dtbo_list, dtbo_ids):
        renamed_name = "{}_{}".format(target, dtbo_name.replace("/", "_"))
        config_content.append(renamed_name)
        config_content.append("  id={}".format(dtbo_id))

    write_file(
        name = "{}_dtbo_config".format(stem),
        out = "{}_dtbo.cfg".format(stem),
        content = config_content,
    )

    dtbo_image(
        name = "{}_dtbo_image".format(stem),
        srcs = ["//qcom/opensource/devicetree:{}_dtbos".format(target)],
        config_file = ":{}_dtbo_config".format(stem),
    )

    dtb_image(
        name = "{}_dtb_image".format(stem),
        srcs = ["//qcom/opensource/devicetree:{}_dtb_bins".format(target)],
        out = "{}/dtb.img".format(stem),
    )

    define_techpack_dtbs(stem, target)
