# SPDX-License-Identifier: GPL-2.0

subdir-ccflags-y += -I$(srctree)/$(KBUILD_EXT_PREFIX)arch/arm64/include
subdir-ccflags-y += -I$(srctree)/$(KBUILD_EXT_PREFIX).
subdir-ccflags-y += -I$(srctree)/$(KBUILD_EXT_PREFIX)include/linux
subdir-ccflags-y += -I$(srctree)/$(KBUILD_EXT_PREFIX)include/uapi
subdir-ccflags-y += -I$(srctree)/$(KBUILD_EXT_PREFIX)drivers/dma
subdir-ccflags-y += -I$(srctree)/$(KBUILD_EXT_PREFIX)drivers/remoteproc

subdir-ccflags-y += -I$(srctree)

LINUXINCLUDE := -I$(srctree)/$(KBUILD_EXT_PREFIX)include \
                -I$(srctree)/$(KBUILD_EXT_PREFIX)include/uapi \
                $(LINUXINCLUDE)

obj-y += drivers/
obj-y += kernel/
obj-y += mm/
obj-y += net/
obj-y += sound/
obj-y += lib/
obj-y += arch/arm64/gunyah/
