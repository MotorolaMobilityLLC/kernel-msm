def register_modules(registry):
    registry.register(
        name = "drivers/block/zram/zram",
        out = "zram.ko",
        config = "CONFIG_ZRAM",
        srcs = [
            # do not sort
            "drivers/block/zram/zcomp_qti.c",
            "drivers/block/zram/zram_drv_qti.c",
            "drivers/block/zram/zcomp.h",
            "drivers/block/zram/zram_drv_qti.h",
            "drivers/soc/qcom/qpace/qpace.h",
            "drivers/block/zram/qpace_zram_src.h",
            "drivers/block/zram/qpace_zcomp_src.h",
        ],
        conditional_srcs = {
            "CONFIG_ZRAM_BACKEND_LZO": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_lzo.c",
                    "drivers/block/zram/backend_lzo.h",
                    "drivers/block/zram/backend_lzorle.c",
                    "drivers/block/zram/backend_lzorle.h",
                ],
            },
            "CONFIG_ZRAM_BACKEND_LZ4": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_lz4.c",
                    "drivers/block/zram/backend_lz4.h",
                ],
            },
            "CONFIG_ZRAM_BACKEND_LZ4HC": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_lz4hc.c",
                    "drivers/block/zram/backend_lz4hc.h",
                ],
            },
            "CONFIG_ZRAM_BACKEND_ZSTD": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_zstd.c",
                    "drivers/block/zram/backend_zstd.h",
                ],
            },
            "CONFIG_ZRAM_BACKEND_DEFLATE": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_deflate.c",
                    "drivers/block/zram/backend_deflate.h",
                ],
            },
            "CONFIG_ZRAM_BACKEND_842": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_842.c",
                    "drivers/block/zram/backend_842.h",
                ],
            },
            "CONFIG_ZRAM_ANDROID_IOCTL": {
                True: [
                    # do not sort
                    "drivers/block/zram/zram_ioctl.c",
                    "drivers/block/zram/zram_ioctl.h",
                ],
            },
            "CONFIG_QTI_PAGE_COMPRESSION_ENGINE": {
                True: [
                    # do not sort
                    "drivers/block/zram/backend_qpace.c",
                    "drivers/block/zram/backend_qpace.h",
                ],
            },
        },
        deps = [
            # do not sort
            "drivers/soc/qcom/qpace/qpace_drv",
            "mm/zsmalloc",
        ],
    )
