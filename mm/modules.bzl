def register_modules(registry):
    registry.register(
        name = "mm/zsmalloc",
        out = "zsmalloc.ko",
        config = "CONFIG_ZSMALLOC",
        srcs = [
            # do not sort
            "mm/zsmalloc.c",
            "mm/zpdesc.h",
        ],
        hdrs = [
            "include/linux/zsmalloc.h",
        ],
        includes = ["include"],
    )
