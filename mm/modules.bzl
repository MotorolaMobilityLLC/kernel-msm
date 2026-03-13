def register_modules(registry):
    registry.register(
        name = "mm/zsmalloc",
        out = "zsmalloc.ko",
        config = "CONFIG_ZSMALLOC",
        srcs = [
            # do not sort
            "mm/qti_zsmalloc.c",
            "mm/zpdesc.h",
        ],
        hdrs = [
            "include/linux/zsmalloc_qti.h",
        ],
        includes = ["include"],
    )
