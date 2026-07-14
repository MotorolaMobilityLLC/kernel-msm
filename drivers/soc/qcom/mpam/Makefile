# SPDX-License-Identifier: GPL-2.0

SOC_STAGING := $(abspath $(src)/../../../..)
CFLAGS_cpu_mpam.o += -iquote $(SOC_STAGING)/kernel/sched/walt

ccflags-y += -I$(src)

obj-$(CONFIG_QTI_MPAM) += mpam_drv.o
mpam_drv-objs += mpam.o mpam_rpmsg.o mpam_notifier.o

obj-$(CONFIG_QTI_CPU_MPAM_INTERFACE) += cpu_mpam_drv.o
cpu_mpam_drv-objs += cpu_mpam.o cpu_mpam_monitor.o

obj-$(CONFIG_QTI_PLATFORM_MPAM_INTERFACE) += platform_mpam.o

obj-$(CONFIG_QTI_MPAM_MSC) += mpam_msc.o

obj-$(CONFIG_QTI_MPAM_MSC_SLC) += mpam_msc_slc.o

obj-$(CONFIG_QTI_SLC_MPAM_INTERFACE) += slc_mpam_drv.o
slc_mpam_drv-objs += slc_mpam.o slc_mpam_monitor.o

