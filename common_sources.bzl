# SPDX-License-Identifier: GPL-2.0

"""
Macros to define rules for sources which we want to take directly from ACK.

These files are very lightly modified or built exactly from ACK and aren't
suitable to be system_dlkm modules. We cannot reference them directly in DDK
module sources due to DDK limitations that exist today.
"""

load("@bazel_skylib//rules:copy_file.bzl", "copy_file")

COPY_FILES = [
    "drivers/leds/trigger/ledtrig-pattern.c",
    "drivers/char/virtio_console.c",
    "drivers/virtio/virtio_input.c",
    "drivers/block/virtio_blk.c",
    "net/core/failover.c",
    "drivers/net/net_failover.c",
    "drivers/net/virtio_net.c",
    # arm_ffa.ko files start
    "drivers/firmware/arm_ffa/bus.c",
    "drivers/firmware/arm_ffa/common.h",
    "drivers/firmware/arm_ffa/driver.c",
    "drivers/firmware/arm_ffa/smccc.c",
    # arm_ffa.ko files end
    # arm_spe_pmu.ko file start
    "drivers/perf/arm_spe_pmu.c",
    # arm_spe_pmu.ko file end
    # cfg80211.ko files start
    "net/wireless/ap.c",
    "net/wireless/certs/sforshee.hex",
    "net/wireless/certs/wens.hex",
    "net/wireless/chan.c",
    "net/wireless/core.c",
    "net/wireless/core.h",
    "net/wireless/debugfs.c",
    "net/wireless/debugfs.h",
    "net/wireless/ethtool.c",
    "net/wireless/ibss.c",
    "net/wireless/Kconfig",
    "net/wireless/Makefile",
    "net/wireless/mesh.c",
    "net/wireless/mlme.c",
    "net/wireless/nl80211.c",
    "net/wireless/nl80211.h",
    "net/wireless/ocb.c",
    "net/wireless/of.c",
    "net/wireless/pmsr.c",
    "net/wireless/radiotap.c",
    "net/wireless/rdev-ops.h",
    "net/wireless/reg.c",
    "net/wireless/reg.h",
    "net/wireless/scan.c",
    "net/wireless/sme.c",
    "net/wireless/sysfs.c",
    "net/wireless/sysfs.h",
    "net/wireless/tests/chan.c",
    "net/wireless/tests/fragmentation.c",
    "net/wireless/tests/Makefile",
    "net/wireless/tests/module.c",
    "net/wireless/tests/scan.c",
    "net/wireless/tests/util.c",
    "net/wireless/tests/util.h",
    "net/wireless/trace.c",
    "net/wireless/trace.h",
    "net/wireless/util.c",
    "net/wireless/wext-compat.c",
    "net/wireless/wext-compat.h",
    "net/wireless/wext-core.c",
    "net/wireless/wext-priv.c",
    "net/wireless/wext-proc.c",
    "net/wireless/wext-sme.c",
    "net/wireless/wext-spy.c",
    "net/sched/sch_mqprio.c",
    "net/sched/sch_mqprio_lib.c",
    "net/sched/sch_mqprio_lib.h",
    "net/sched/sch_cbs.c",
    "net/sched/sch_etf.c",
    "net/sched/cls_flower.c",
    # cfg80211.ko files end
    "drivers/mfd/qcom-pm8008.c",
    "drivers/regulator/qcom-pm8008-regulator.c",
    "drivers/tty/rpmsg_tty.c",
    #zram.ko files begin
    "drivers/block/zram/zram_drv.c",
    "drivers/block/zram/zram_drv.h",
    "drivers/block/zram/zcomp.c",
    "drivers/block/zram/zcomp.h",
    "drivers/block/zram/backend_842.c",
    "drivers/block/zram/backend_842.h",
    "drivers/block/zram/backend_deflate.c",
    "drivers/block/zram/backend_deflate.h",
    "drivers/block/zram/backend_lz4.c",
    "drivers/block/zram/backend_lz4.h",
    "drivers/block/zram/backend_lz4hc.c",
    "drivers/block/zram/backend_lz4hc.h",
    "drivers/block/zram/backend_lzo.c",
    "drivers/block/zram/backend_lzo.h",
    "drivers/block/zram/backend_lzorle.c",
    "drivers/block/zram/backend_lzorle.h",
    "drivers/block/zram/backend_zstd.c",
    "drivers/block/zram/backend_zstd.h",
    "drivers/block/zram/zram_ioctl.c",
    "drivers/block/zram/zram_ioctl.h",
    "drivers/mmc/host/sdhci-msm.c",
    "drivers/mmc/host/sdhci.h",
    "drivers/mmc/host/sdhci-cqhci.h",
    "drivers/mmc/host/sdhci-pltfm.h",
    "drivers/mmc/host/cqhci-crypto.c",
    "drivers/mmc/host/cqhci-crypto.h",
    #zram.ko files end
    #zsmalloc.ko file begin
    "mm/zsmalloc.c",
    "include/linux/zsmalloc.h",
    "mm/zpdesc.h",
    #zsmalloc.ko files end
    # mac80211.ko files start
    "net/mac80211/aead_api.c",
    "net/mac80211/aead_api.h",
    "net/mac80211/aes_ccm.h",
    "net/mac80211/aes_cmac.c",
    "net/mac80211/aes_cmac.h",
    "net/mac80211/aes_gcm.h",
    "net/mac80211/aes_gmac.c",
    "net/mac80211/aes_gmac.h",
    "net/mac80211/agg-rx.c",
    "net/mac80211/agg-tx.c",
    "net/mac80211/airtime.c",
    "net/mac80211/cfg.c",
    "net/mac80211/chan.c",
    "net/mac80211/debug.h",
    "net/mac80211/debugfs.c",
    "net/mac80211/debugfs.h",
    "net/mac80211/debugfs_key.c",
    "net/mac80211/debugfs_key.h",
    "net/mac80211/debugfs_netdev.c",
    "net/mac80211/debugfs_netdev.h",
    "net/mac80211/debugfs_sta.c",
    "net/mac80211/debugfs_sta.h",
    "net/mac80211/driver-ops.c",
    "net/mac80211/driver-ops.h",
    "net/mac80211/drop.h",
    "net/mac80211/eht.c",
    "net/mac80211/ethtool.c",
    "net/mac80211/fils_aead.c",
    "net/mac80211/fils_aead.h",
    "net/mac80211/he.c",
    "net/mac80211/ht.c",
    "net/mac80211/ibss.c",
    "net/mac80211/ieee80211_i.h",
    "net/mac80211/iface.c",
    "net/mac80211/key.c",
    "net/mac80211/key.h",
    "net/mac80211/led.c",
    "net/mac80211/led.h",
    "net/mac80211/link.c",
    "net/mac80211/main.c",
    "net/mac80211/mesh.c",
    "net/mac80211/mesh.h",
    "net/mac80211/mesh_hwmp.c",
    "net/mac80211/mesh_pathtbl.c",
    "net/mac80211/mesh_plink.c",
    "net/mac80211/mesh_ps.c",
    "net/mac80211/mesh_sync.c",
    "net/mac80211/michael.c",
    "net/mac80211/michael.h",
    "net/mac80211/mlme.c",
    "net/mac80211/ocb.c",
    "net/mac80211/offchannel.c",
    "net/mac80211/parse.c",
    "net/mac80211/pm.c",
    "net/mac80211/rate.c",
    "net/mac80211/rate.h",
    "net/mac80211/rc80211_minstrel_ht.c",
    "net/mac80211/rc80211_minstrel_ht.h",
    "net/mac80211/rc80211_minstrel_ht_debugfs.c",
    "net/mac80211/rx.c",
    "net/mac80211/s1g.c",
    "net/mac80211/scan.c",
    "net/mac80211/spectmgmt.c",
    "net/mac80211/sta_info.c",
    "net/mac80211/sta_info.h",
    "net/mac80211/status.c",
    "net/mac80211/tdls.c",
    "net/mac80211/tkip.c",
    "net/mac80211/tkip.h",
    "net/mac80211/trace.c",
    "net/mac80211/trace.h",
    "net/mac80211/trace_msg.h",
    "net/mac80211/tx.c",
    "net/mac80211/util.c",
    "net/mac80211/vht.c",
    "net/mac80211/wbrf.c",
    "net/mac80211/wep.c",
    "net/mac80211/wep.h",
    "net/mac80211/wme.c",
    "net/mac80211/wme.h",
    "net/mac80211/wpa.c",
    "net/mac80211/wpa.h",
    # mac80211.ko files end
    #gpio-sbu-mux.ko files begin
    "drivers/usb/typec/mux/gpio-sbu-mux.c",
    #gpio-sbu-mux.ko files end
]

def define_common_upstream_files():
    for file in COPY_FILES:
        copy_file(
            name = "copied-" + file,
            src = "//common:{}".format(file),
            out = file,
        )

    # TODO: Use hermetic_genrule when prebuilt `patch` tool is available.
    native.genrule(
        name = "patched-drivers/regulator/qti_fixed_regulator.c",
        srcs = [
            "//common:drivers/regulator/fixed.c",
            ":drivers/regulator/fixed.diff",
        ],
        outs = ["drivers/regulator/qti_fixed_regulator.c"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :drivers/regulator/fixed.diff) $(execpath //common:drivers/regulator/fixed.c)",
    )

    native.genrule(
        name = "patched-drivers/net/virtio_net.c",
        srcs = [
            "//common:drivers/net/virtio_net.c",
            ":drivers/net/virtio_net_fix.diff",
        ],
        outs = ["drivers/net/virtio_net_fixed.c"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :drivers/net/virtio_net_fix.diff) $(execpath //common:drivers/net/virtio_net.c)",
    )

    native.genrule(
        name = "patched-drivers/block/zram/zram_drv.c",
        srcs = [
            "//common:drivers/block/zram/zram_drv.c",
            ":drivers/block/zram/zram_drv.diff",
        ],
        outs = ["drivers/block/zram/zram_drv_qti.c"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :drivers/block/zram/zram_drv.diff) $(execpath //common:drivers/block/zram/zram_drv.c)",
    )

    native.genrule(
        name = "patched-drivers/block/zram/zram_drv.h",
        srcs = [
            "//common:drivers/block/zram/zram_drv.h",
            ":drivers/block/zram/zram_drv_header.diff",
        ],
        outs = ["drivers/block/zram/zram_drv_qti.h"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :drivers/block/zram/zram_drv_header.diff) $(execpath //common:drivers/block/zram/zram_drv.h)",
    )

    native.genrule(
        name = "patched-mm/zsmalloc.c",
        srcs = [
            "//common:mm/zsmalloc.c",
            ":mm/zsmalloc.diff",
        ],
        outs = ["mm/qti_zsmalloc.c"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :mm/zsmalloc.diff) $(execpath //common:mm/zsmalloc.c)",
    )

    native.genrule(
        name = "patched-include/linux/zsmalloc.h",
        srcs = [
            "//common:include/linux/zsmalloc.h",
            ":include/linux/zsmalloc_header.diff",
        ],
        outs = ["include/linux/zsmalloc_qti.h"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :include/linux/zsmalloc_header.diff) $(execpath //common:include/linux/zsmalloc.h)",
    )

    native.genrule(
        name = "patched-drivers/block/zram/zcomp.c",
        srcs = [
            "//common:drivers/block/zram/zcomp.c",
            ":drivers/block/zram/zcomp.diff",
        ],
        outs = ["drivers/block/zram/zcomp_qti.c"],
        cmd = "patch --follow-symlinks -o $@ -i $(execpath :drivers/block/zram/zcomp.diff) $(execpath //common:drivers/block/zram/zcomp.c)",
    )

def _unpack_archive_impl(ctx):
    archive = ctx.file.archive
    unpack_dir = ctx.actions.declare_directory(ctx.label.name)

    archive_path = archive.path
    if archive_path.endswith(".zip"):
        unpack_cmd = "unzip -q {} -d {}".format(archive_path, unpack_dir.path)
    elif archive_path.endswith(".tar.gz") or archive_path.endswith(".tgz"):
        unpack_cmd = "tar -xzf {} -C {}".format(archive_path, unpack_dir.path)
    elif archive_path.endswith(".tar"):
        unpack_cmd = "tar -xf {} -C {}".format(archive_path, unpack_dir.path)
    else:
        fail("Unsupported archive format: {}".format(archive_path))

    ctx.actions.run_shell(
        inputs = [archive],
        outputs = [unpack_dir],
        command = unpack_cmd,
    )

    return [DefaultInfo(files = depset([unpack_dir]))]

unpack_archive = rule(
    implementation = _unpack_archive_impl,
    attrs = {
        "archive": attr.label(allow_single_file = True),
    },
)
