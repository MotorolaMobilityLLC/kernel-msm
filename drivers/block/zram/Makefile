# SPDX-License-Identifier: GPL-2.0
ccflags-y += -I$(src)

obj-$(CONFIG_ZRAM) += zram.o
zram-y += zcomp_qti.o
zram-y += zram_drv_qti.o
zram-$(CONFIG_ZRAM_BACKEND_LZO) += backend_lzo.o
zram-$(CONFIG_ZRAM_BACKEND_LZO) += backend_lzorle.o
zram-$(CONFIG_ZRAM_BACKEND_LZ4) += backend_lz4.o
zram-$(CONFIG_ZRAM_BACKEND_LZ4HC) += backend_lz4hc.o
zram-$(CONFIG_ZRAM_BACKEND_ZSTD) += backend_zstd.o
zram-$(CONFIG_ZRAM_BACKEND_DEFLATE) += backend_deflate.o
zram-$(CONFIG_ZRAM_BACKEND_842) += backend_842.o
zram-$(CONFIG_ZRAM_ANDROID_IOCTL) += zram_ioctl.o
zram-$(CONFIG_QTI_PAGE_COMPRESSION_ENGINE) += backend_qpace.o

