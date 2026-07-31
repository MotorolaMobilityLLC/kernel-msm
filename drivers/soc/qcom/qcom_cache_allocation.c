// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#define pr_fmt(fmt) "%s: " fmt, __func__

#include <linux/cpufreq.h>
#include <linux/delay.h>
#include <linux/devfreq.h>
#include <linux/jiffies.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include <linux/units.h>
#include <soc/qcom/mpam.h>
#include <soc/qcom/cpu_mpam.h>
#include <soc/qcom/mpam_msc.h>

#define CREATE_TRACE_POINTS
#include "trace-cache_allocation.h"

#define CONFIG_QTI_GPU_RESOURCE_ENABLED 0
#define CLIENT_NUM_2 2
#define K_F 1831  /* 19200000/1024/1024 * 100 */
#define SAMPLING_MS 160
#define GOV_NAME_LEN 20
#define RETRY_COUNT 3
#define DEFAULT_WEIGHT_PROPORTION 50
#define boost_dection(ptr, idx) ({ \
	(ptr->cpu_freq_curr[idx] - ptr->cpu_freq_prev[idx]) \
		> ptr->config->freq_cfg[idx].cpu_boost_thresh ? 1 : 0; })

#define cache_get(ptr, member) ({	\
	(mpam_version.version >= 0x10002) ?	\
	ptr->V2.member : ptr->V1.member; })

enum {
	APPS = 0,
	GPU,
	NSP,
	CAMERA,
	VIDEO,
	CLIENT_MAX,
};

struct freq_mon_config {
	int cluster_id;
	u32 cpu_boost_thresh;
	u32 cpu_restore_thresh;
	u32 cpu_instant_thresh[2];
	u32 gpu_instant_thresh;
};

struct client_ratio_gear {
	int cpu_gear;
	int gpu_gear;
};

struct bw_ratio_config {
	int *bw_mon_ratio_thresh;
	int bw_mon_ratio_thresh_size;
	struct client_ratio_gear *bw_gear;
	int bw_gear_size;
};

struct cpu_mpam_config {
	int tp;
	int mbwu;
	int bw_ratio;
};

struct soc_config {
	struct freq_mon_config *freq_cfg;
	struct bw_ratio_config *bw_ratio_cfg;
	struct cpu_mpam_config *cpu_mpam_cfg;
};

struct bw_monitor_data {
	u64 last_timestamp;
	u64 last_byte_cnt;
	u64 timestamp;
	u64 byte_cnt;
};

struct capacity_info  {
	uint32_t slc_mon_function;
	uint64_t last_capture_time;
	uint32_t num_cache_lines;
} __packed;

struct slc_mon_stats  {
	uint32_t slc_mon_function;
	uint64_t last_capture_time;
	uint32_t num_cache_lines;
	uint64_t num_rd_misses;
	uint64_t slc_fe_bytes;
	uint64_t slc_be_bytes;
} __packed;

struct mon_info  {
	uint32_t slc_mon_function;
	uint64_t last_capture_time;
	uint64_t mon_data;
};

union mon_values {
	struct capacity_info capacity;
	struct mon_info misses;
	struct mon_info fe_stats;
	struct mon_info be_stats;
	struct slc_mon_stats mon_stats;
	struct mon_info ref;
} __packed;

struct slc_mon_value {
	struct slc_mon_stats *prev;
	struct slc_mon_stats *curr;
};

struct slc_mon_ref {
	uint32_t cap_kb;
	uint64_t fe_mbps;
	uint64_t be_mbps;
};

struct cpu_mpam_mon_ref {
	uint32_t time_delta;
	uint32_t mon_enable_map[MONITOR_MAX];
	uint32_t csu_mon_cnt[MONITOR_MAX];
	uint64_t mbw_mon_bw[MONITOR_MAX];
	int bw_portion[MONITOR_MAX];
	int l2_tp[MONITOR_MAX];
	int slc_req[MONITOR_MAX];
} __packed;

struct cpu_mpam_mon_value {
	struct monitors_value *cpu_mon_prev;
	struct monitors_value *cpu_mon_curr;
};

struct cpu_mpam_part_config {
	int part_id;
	int monitor_id;
	int monitor_en;
	int apps_p0_gears;
	int gpu_gears;
	struct mpam_config_val *mpam_val;

};

struct cache_allocation {
	struct device *dev;
	struct devfreq *df;
	struct device_node *gpu_np;
	struct soc_config *config;
	u32 *cpu_freq_prev;
	u32 *cpu_freq_curr;
	u32 gpu_freq_prev;
	u32 gpu_freq_curr;
	int freq_mon_status;
	bool enable_monitor;
	bool enable_thread_mpam;
	bool thread_mpam_triggered;
	bool running_flag;
	int cluster_num;
	u32 slc_size_kb;
	int *client_input;
	int *client_input_ext;
	int *thread_mpam_input;
	int sampling_time_ms;
	struct delayed_work work;
	struct mutex lock;
	void __iomem *mon_base;
	struct monitors_value *cpu_mon_base;
	struct bw_monitor_data *bw_monitor_data;
	struct slc_msc_info *slc_msc_info;
	struct slc_mon_value *slc_mon_value;
	struct cpu_mpam_mon_value *cpu_mon_value;
	struct cpu_mpam_mon_ref *cpu_mpam_ref;
	bool bw_mon_ratio_gov_flag;
	bool fe_be_weight_gov_flag;
	int bw_mon_ratio_status;
	int fe_be_weight_status[CLIENT_MAX];
	int win_count_config;
	int win_count;
	bool win_active;
	int current_governor;
	int wt_prop;
	int l2_tp_per_cache;
	int l2_mbwu;
	int cpu_mpam_bw_ratio;
	int cpu_mpam_bw_ratio_thresh;
};

struct slc_monitor_cfg {
	int msc_id;
	int client_id;
	int monitor_index;
};

enum slc_mon_function {
	CACHE_CAPACITY_CONFIG,
	CACHE_READ_MISS_CONFIG,
	CACHE_FE_MON_CONFIG,
	CACHE_BE_MON_CONFIG,
	CACHE_TOTAL_FE_MON_CONFIG,
	CACHE_TOTAL_BE_MON_CONFIG,
	CACHE_MON_STATS_READ,
	CACHE_TOTAL_MON_STATS_READ,
};

enum {
	GEAR_BYPASS = 0,
	GEAR_LVL_1,
	GEAR_LVL_2,
	GEAR_LVL_3,
	GEAR_LVL_4,
	GEAR_LVL_5,
	GEAR_LVL_6,
	GEAR_LVL_7,
	GEAR_LVL_8,
	GEAR_LVL_9,
	GEAR_LVL_10,
	GEAR_LVL_11,
	GEAR_LVL_12,
	GEAR_LVL_13,
	GEAR_LVL_MAX,
};

int lookup_table[GEAR_LVL_MAX][2] = {
	{0, 0},
	{1, 512},
	{2, 1024},
	{3, 1536},
	{4, 2048},
	{5, 2560},
	{6, 3072},
	{7, 3584},
	{8, 4096},
	{9, 4608},
	{10, 5120},
	{11, 5632},
	{12, 6144},
	{13, 6656}
};

struct slc_mon_ref client_ref[CLIENT_MAX];
static struct cpu_mpam_part_config cpu_mpam_value[MONITOR_MAX];

static char *client[] = {
	"cpu",
	"gpu",
	"nsp",
	"camera",
	"video",
};

static struct msc_query msc_queries[] = {
	[APPS] = {
		.qcom_msc_id = {0, 0, 2},
		.part_id = 0,
		.client_id = 0,
	},
	[GPU] = {
		.qcom_msc_id = {0, 0, 2},
		.part_id = 0,
		.client_id = 4,
	},
	[NSP] = {
		.qcom_msc_id = {0, 0, 2},
		.part_id = 0,
		.client_id = 3,
	},
	[CAMERA] = {
		.qcom_msc_id = {0, 0, 2},
		.part_id = 0,
		.client_id = 1,
	},
	[VIDEO] = {
		.qcom_msc_id = {0, 0, 2},
		.part_id = 0,
		.client_id = 5,
	},
};

static struct slc_monitor_cfg slc_config[] = {
	[0] = {
		.msc_id = 3,
		.client_id = 0x1,
		.monitor_index = 0,
	},
	[1] = {
		.msc_id = 3,
		.client_id = 0x2,
		.monitor_index = 1,
	},
	[2] = {
		.msc_id = 3,
		.client_id = 0x10,
		.monitor_index = 2,
	},
	[3] = {
		.msc_id = 3,
		.client_id = 0x100,
		.monitor_index = 3,
	},
};

static char *gov_list[] = {
	"FREQ_MON_GOV",
	"BW_MON_RATIO_GOV",
	"FE_BE_WEIGHT_GOV",
};

#define QCOM_CACHE_ALLOCATION_ATTR_STORE(name)							\
static ssize_t name##_store(struct device *dev,						\
		struct device_attribute *attr, const char *buf, size_t count)			\
{												\
	struct cache_allocation *pd = dev_get_drvdata(dev);					\
	int val;										\
												\
	if (kstrtoint(buf, 0, &val))								\
		return -EINVAL;									\
												\
	if (val < 0) {										\
		pr_err("input error\n");							\
		return -EINVAL;									\
	}											\
												\
	mutex_lock(&pd->lock);									\
	if (pd->enable_monitor && pd->running_flag) {						\
		pd->running_flag = false;							\
		cancel_delayed_work_sync(&pd->work);						\
	}											\
												\
	pd->name = val;										\
	if (pd->enable_monitor && !pd->running_flag) {						\
		pd->running_flag = true;							\
		schedule_delayed_work(&pd->work, msecs_to_jiffies(pd->sampling_time_ms));	\
	}											\
	mutex_unlock(&pd->lock);								\
	return count;										\
}												\

struct mpam_ver_ret mpam_version;

static int lookup_ceil(int input)
{
	int i;

	if (input < lookup_table[0][1])
		return lookup_table[0][0];

	if (input > lookup_table[GEAR_LVL_MAX - 1][1])
		return lookup_table[GEAR_LVL_MAX - 1][0];

	for (i = 0; i < GEAR_LVL_MAX; i++) {
		if (input <= lookup_table[i][1])
			return lookup_table[i][0];
	}

	return 0;
}

static void cpu_gpu_freq_update(struct cache_allocation *pdev)
{
	int i;

	for (i = 0; i < pdev->cluster_num; i++) {
		pdev->cpu_freq_prev[i] = pdev->cpu_freq_curr[i];
		pdev->cpu_freq_curr[i] =
				cpufreq_quick_get(pdev->config->freq_cfg[i].cluster_id);
		trace_cache_alloc_cpu_update(i, pdev->cpu_freq_prev[i],
							pdev->cpu_freq_curr[i]);
	}

#if IS_ENABLED(CONFIG_QTI_GPU_RESOURCE_ENABLED)
	struct devfreq *devfreq = pdev->df;
	unsigned long cur_freq = 0;
	pdev->gpu_freq_prev = pdev->gpu_freq_curr;

	mutex_lock(&devfreq->lock);
	devfreq->profile->get_cur_freq(devfreq->dev.parent, &cur_freq);
	mutex_unlock(&devfreq->lock);

	pdev->gpu_freq_curr = DIV_ROUND_UP(cur_freq, HZ_PER_MHZ);
	trace_cache_alloc_gpu_update(pdev->gpu_freq_prev, pdev->gpu_freq_curr);
#endif
}

static int save_gear_for_client(struct cache_allocation *pdev)
{
	int i, ret = 0;

	for (i = 0; i < CLIENT_MAX; i++) {
		ret = msc_system_get_partition(SLC, &msc_queries[i],
					&pdev->client_input_ext[i]);
		if (ret < 0) {
			pr_err("fail to get cpu cache partition, ret=%d, client=%d\n", ret, i);
			return ret;
		}
	}

	return ret;
}

static void restore_gear_for_client(struct cache_allocation *pdev)
{
	int i;

	for (i = 0; i < CLIENT_MAX; i++)
		pdev->client_input[i] = pdev->client_input_ext[i];
}

static int cache_allocation_configure(struct cache_allocation *pdev, int client_num)
{
	int ret = 0, gear_val[CLIENT_MAX], i;

	for (i = 0; i < client_num; i++) {
		ret = msc_system_get_partition(SLC, &msc_queries[i], &gear_val[i]);
		if (ret < 0) {
			pr_err("fail to get %s cache partition, ret=%d\n", client[i], ret);
			return ret;
		}

		ret = msc_system_set_partition(SLC, &msc_queries[i], &pdev->client_input[i]);
		if (ret < 0) {
			if (ret == -EREMOTEIO) {
				for (int i = 0; i < RETRY_COUNT; i++) {
					ret = msc_system_set_partition(SLC, &msc_queries[i],
								&pdev->client_input[i]);
					if (ret < 0)
						pr_warn("set APPS Retry %d failed, ret=%d\n",
										i + 1, ret);
					else
						break;
				}
			} else
				pr_err("fail to set cpu cache partition, ret=%d\n", ret);
			return ret;
		}

		trace_cache_alloc_config_update(i, pdev->client_input[i]);
	}

	return ret;
}

static void module_bw_monitor(struct cache_allocation *pdev,
				struct slc_monitor_cfg *cfg, u64 *mbps, int idx)
{
	int index;
	union platform_monitor_value data, *pdata;

	index = cfg->monitor_index;
	pdata = pdev->mon_base + index * ((mpam_version.version >= 0x10002) ?
				sizeof(data.V2) : sizeof(data.V1));

	pdev->bw_monitor_data[idx].last_timestamp = pdev->bw_monitor_data[idx].timestamp;
	pdev->bw_monitor_data[idx].last_byte_cnt = pdev->bw_monitor_data[idx].byte_cnt;
	pdev->bw_monitor_data[idx].timestamp = cache_get(pdata, last_capture_time);
	pdev->bw_monitor_data[idx].byte_cnt = cache_get(pdata, bwmon_byte_count);

	trace_cache_alloc_timestamp(pdev->bw_monitor_data[idx].timestamp, idx);
	trace_cache_alloc_byte_cnt(pdev->bw_monitor_data[idx].byte_cnt, idx);

	if (pdev->bw_monitor_data[idx].timestamp ==
			pdev->bw_monitor_data[idx].last_timestamp) {
		*mbps = 0;
		return;
	}

	*mbps = (pdev->bw_monitor_data[idx].byte_cnt -
				pdev->bw_monitor_data[idx].last_byte_cnt) * K_F /
				((pdev->bw_monitor_data[idx].timestamp -
					pdev->bw_monitor_data[idx].last_timestamp) * 100);
}

static void platform_bw_thresh_monitor(struct cache_allocation *pdev, u64 *ratio)
{
	u64 m_mbps = 0;
	u64 l_mbps = 0;
	u64 cpu_mbps = 0;
	u64 gpu_mbps = 0;

	pdev->win_count++;
	if (pdev->win_count_config == pdev->win_count) {
		module_bw_monitor(pdev, &slc_config[0], &m_mbps, 0);
		module_bw_monitor(pdev, &slc_config[1], &l_mbps, 1);
		cpu_mbps = m_mbps + l_mbps;
		module_bw_monitor(pdev, &slc_config[2], &gpu_mbps, 2);

		if (gpu_mbps == 0)
			*ratio = pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[3] + 1;
		else
			*ratio = 100 * cpu_mbps / gpu_mbps;
		trace_cache_alloc_bw_ratio(m_mbps, l_mbps, cpu_mbps, gpu_mbps, *ratio);
		pdev->win_count = 0;
		pdev->win_active = true;

		return;
	}

	pdev->win_active = false;
}

static void freq_mon_prefer_cpu_gov(struct cache_allocation *pdev)
{
	int ret = 0;

	if (pdev->freq_mon_status != 1 &&
			(boost_dection(pdev, 0) || boost_dection(pdev, 1))) {
		pdev->freq_mon_status = 1;
	} else if (pdev->freq_mon_status != 2 &&
			((pdev->cpu_freq_curr[0] >= pdev->cpu_freq_prev[0]) ||
			(pdev->cpu_freq_curr[1] >= pdev->cpu_freq_prev[1]))) {
		pdev->freq_mon_status = 2;
		pdev->client_input[APPS] = GEAR_LVL_10;
		pdev->client_input[GPU] = GEAR_LVL_6;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
		if (ret < 0) {
			WARN_ON(1);
			return;
		}
	} else if (pdev->freq_mon_status != 3 &&
			((pdev->cpu_freq_curr[0] <=
					pdev->config->freq_cfg[0].cpu_restore_thresh) &&
			(pdev->cpu_freq_curr[1] <=
					pdev->config->freq_cfg[1].cpu_restore_thresh))) {
		pdev->freq_mon_status = 3;
		pdev->client_input[APPS] = GEAR_LVL_10;
		pdev->client_input[GPU] = GEAR_LVL_11;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
		if (ret < 0) {
			WARN_ON(1);
			return;
		}
	} else if (pdev->freq_mon_status != 4 &&
			pdev->cpu_freq_curr[0] < pdev->cpu_freq_prev[0] &&
			pdev->cpu_freq_curr[1] < pdev->cpu_freq_prev[1]) {
		pdev->freq_mon_status = 4;
	}
}

static void freq_mon_prefer_gpu_gov(struct cache_allocation *pdev)
{
	int ret = 0;

	if (pdev->freq_mon_status != 5 &&
	   (pdev->cpu_freq_curr[0] < pdev->config->freq_cfg[0].cpu_instant_thresh[0] ||
	   pdev->cpu_freq_curr[1] < pdev->config->freq_cfg[1].cpu_instant_thresh[0])) {
		pdev->freq_mon_status = 5;
		pdev->client_input[APPS] = GEAR_LVL_5;
		pdev->client_input[GPU] = GEAR_LVL_11;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	} else if (pdev->freq_mon_status != 6 &&
			((pdev->cpu_freq_curr[0] >=
					pdev->config->freq_cfg[0].cpu_instant_thresh[0] &&
			pdev->cpu_freq_curr[0] <
					pdev->config->freq_cfg[0].cpu_instant_thresh[1]) ||
			(pdev->cpu_freq_curr[0] >=
					pdev->config->freq_cfg[1].cpu_instant_thresh[0] &&
			pdev->cpu_freq_curr[1] <
					pdev->config->freq_cfg[1].cpu_instant_thresh[1]))) {
		pdev->freq_mon_status = 6;
		pdev->client_input[APPS] = GEAR_LVL_10;
		pdev->client_input[GPU] = GEAR_LVL_11;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	} else if (pdev->freq_mon_status != 7 &&
			(pdev->cpu_freq_curr[0] >=
					pdev->config->freq_cfg[0].cpu_instant_thresh[1] ||
			pdev->cpu_freq_curr[1] >=
					pdev->config->freq_cfg[1].cpu_instant_thresh[1])){
		pdev->freq_mon_status = 7;
		pdev->client_input[APPS] = GEAR_LVL_10;
		pdev->client_input[GPU] = GEAR_LVL_6;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	}

	if (ret < 0) {
		WARN_ON(1);
		return;
	}
}

static void freq_mon_gov(struct cache_allocation *pdev)
{
	if (pdev->gpu_freq_curr < pdev->config->freq_cfg[0].gpu_instant_thresh)
		freq_mon_prefer_cpu_gov(pdev);
	else if (pdev->gpu_freq_curr > pdev->config->freq_cfg[1].gpu_instant_thresh)
		freq_mon_prefer_gpu_gov(pdev);
}

static void bw_mon_ratio_gov(struct cache_allocation *pdev)
{
	int ret = 0;
	u64 ratio = 0;

	platform_bw_thresh_monitor(pdev, &ratio);
	if (!pdev->win_active)
		return;

	if (pdev->bw_mon_ratio_status != 1 &&
			ratio < pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[0]) {
		pdev->bw_mon_ratio_status = 1;
		pdev->client_input[APPS] = pdev->config->bw_ratio_cfg->bw_gear[0].cpu_gear;
		pdev->client_input[GPU] = pdev->config->bw_ratio_cfg->bw_gear[0].gpu_gear;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	} else if (pdev->bw_mon_ratio_status != 2 &&
			ratio >= pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[0] &&
			ratio < pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[1]) {
		pdev->bw_mon_ratio_status = 2;
		pdev->client_input[APPS] = pdev->config->bw_ratio_cfg->bw_gear[1].cpu_gear;
		pdev->client_input[GPU] = pdev->config->bw_ratio_cfg->bw_gear[1].gpu_gear;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	} else if (pdev->bw_mon_ratio_status != 3 &&
			ratio >= pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[1] &&
			ratio < pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[2]) {
		pdev->bw_mon_ratio_status = 3;
		pdev->client_input[APPS] = pdev->config->bw_ratio_cfg->bw_gear[2].cpu_gear;
		pdev->client_input[GPU] = pdev->config->bw_ratio_cfg->bw_gear[2].gpu_gear;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	} else if (pdev->bw_mon_ratio_status != 4 &&
			ratio >= pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[2] &&
			ratio < pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[3]) {
		pdev->bw_mon_ratio_status = 4;
		pdev->client_input[APPS] = pdev->config->bw_ratio_cfg->bw_gear[3].cpu_gear;
		pdev->client_input[GPU] = pdev->config->bw_ratio_cfg->bw_gear[3].gpu_gear;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	} else if (pdev->bw_mon_ratio_status != 5 &&
			ratio >= pdev->config->bw_ratio_cfg->bw_mon_ratio_thresh[3]) {
		pdev->bw_mon_ratio_status = 5;
		pdev->client_input[APPS] = pdev->config->bw_ratio_cfg->bw_gear[4].cpu_gear;
		pdev->client_input[GPU] = pdev->config->bw_ratio_cfg->bw_gear[4].gpu_gear;
		ret = cache_allocation_configure(pdev, CLIENT_NUM_2);
	}

	if (ret < 0) {
		WARN_ON(1);
		return;
	}
}

static void cpu_mpam_get_monitor_data(struct cache_allocation *pdev)
{
	int i, retry_cnt = 0;
	uint64_t capture_status;
	struct monitors_value *mpam_mon_data, *cpu_mon;

	cpu_mon = pdev->cpu_mon_base;
	for (i = 0; i < pdev->cluster_num; i++) {
		memcpy(pdev->cpu_mon_value[i].cpu_mon_prev,
				pdev->cpu_mon_value[i].cpu_mon_curr, sizeof(struct monitors_value));
		mpam_mon_data = &cpu_mon[i];

		do {
			while (unlikely((capture_status =
					mpam_mon_data->capture_status) % 2) &&
					(retry_cnt < MPAM_MAX_RETRY))
				retry_cnt++;
			memcpy(pdev->cpu_mon_value[i].cpu_mon_curr,
						mpam_mon_data, sizeof(struct monitors_value));
		} while (capture_status != mpam_mon_data->capture_status);
	}
}

static void cpu_mpam_calc_monitor(struct cache_allocation *pdev,
				struct cpu_mpam_part_config *mpam_cur_value, int idx)
{
	int i;
	uint64_t time_delta, bw_sum = 0;
	struct monitors_value *prev, *curr;
	struct cpu_mpam_mon_ref *ref;

	prev  = pdev->cpu_mon_value[idx].cpu_mon_prev;
	curr = pdev->cpu_mon_value[idx].cpu_mon_curr;
	ref = &pdev->cpu_mpam_ref[idx];
	time_delta = (curr->last_capture_time - prev->last_capture_time) * 100;

	for (i = 0; i < MONITOR_MAX; i++) {
		mpam_cur_value[i].monitor_en = curr->mbw_mon_enable_map[i];
		mpam_cur_value[i].monitor_id = i;
		mpam_cur_value[i].part_id = cpu_mpam_find_part_by_monitor_id(i);

		if (!curr->csu_mon_enable_map[i] || !curr->mbw_mon_enable_map[i])
			continue;

		ref->mon_enable_map[i] = 1;
		ref->csu_mon_cnt[i] = curr->csu_mon_value[i] / 16;

		if (curr->mbw_mon_value[i] == 0 ||
			curr->mbw_mon_value[i] <= prev->mbw_mon_value[i] ||
			time_delta == 0)
			continue;

		ref->mbw_mon_bw[i] =
			(curr->mbw_mon_value[i] - prev->mbw_mon_value[i]) * K_F / time_delta;

		bw_sum += ref->mbw_mon_bw[i];

		if (ref->csu_mon_cnt[i] != 0)
			ref->l2_tp[i] = ref->mbw_mon_bw[i] * 1024 / ref->csu_mon_cnt[i];
	}

	if (bw_sum == 0)
		return;

	for (i = 0; i < MONITOR_MAX; i++)
		ref->bw_portion[i] = ref->mbw_mon_bw[i] * 100 / bw_sum;
}

static void cpu_mpam_sync_config(struct cache_allocation *pdev,
					struct cpu_mpam_part_config *mpam_cur_value, int idx)
{
	int i, ret;
	struct cpu_mpam_part_config *val = &cpu_mpam_value[idx];
	struct mpam_read_cache_portion mpam_param;

	if (mpam_cur_value[idx].monitor_en == val->monitor_en &&
		mpam_cur_value[idx].part_id == val->part_id)
		return;

	val->part_id = mpam_cur_value[idx].part_id;
	val->monitor_en = mpam_cur_value[idx].monitor_en;
	val->monitor_id = mpam_cur_value[idx].monitor_id;
	val->apps_p0_gears = pdev->client_input[APPS];
	val->gpu_gears = pdev->client_input[GPU];

	if (!val->monitor_en)
		return;

	mpam_param.part_id = val->part_id + PARTID_RESERVED;

	for (i = 0; i < pdev->cluster_num; i++) {
		mpam_param.msc_id = i;
		ret = qcom_mpam_get_cache_partition(&mpam_param, &val->mpam_val[i]);
		if (ret) {
			pr_err("Error getting default value %d\n", ret);
			val->mpam_val[i].cpbm = UINT_MAX;
		}
		val->mpam_val[i].capacity = 100;
	}
}

static void cpu_mpam_calibrate_monitor_data(struct cache_allocation *pdev)
{
	int i, j;
	struct cpu_mpam_mon_ref *ref;
	uint64_t slc_fe_bytes = 0;

	for (i = 0; i <  pdev->cluster_num; i++) {
		ref = &pdev->cpu_mpam_ref[i];

		for (j = 0; j < MONITOR_MAX; j++)
			slc_fe_bytes = ref->mbw_mon_bw[j];

		if (slc_fe_bytes > pdev->slc_mon_value[APPS].curr->slc_fe_bytes) {
			pdev->slc_mon_value[APPS].curr->slc_be_bytes += slc_fe_bytes -
						pdev->slc_mon_value[APPS].curr->slc_fe_bytes;
			pdev->slc_mon_value[APPS].curr->slc_fe_bytes = slc_fe_bytes;
		}
	}
}

static void cpu_mpam_parse_monitor_data(struct cache_allocation *pdev)
{
	int i;
	struct cpu_mpam_part_config mpam_cur_value[MONITOR_MAX] = {0};

	for (i = 0; i < pdev->cluster_num; i++)
		cpu_mpam_calc_monitor(pdev, mpam_cur_value, i);

	if (pdev->thread_mpam_triggered)
		cpu_mpam_calibrate_monitor_data(pdev);

	for (i = 0; i < MONITOR_MAX; i++)
		cpu_mpam_sync_config(pdev, mpam_cur_value, i);
}

static int cpu_mpam_get_tt_index(struct cache_allocation *pdev)
{
	int i, j, idx = 0, mbwu_max = 0, l2_tp_sum = 0;

	if (pdev->cpu_mpam_bw_ratio < pdev->cpu_mpam_bw_ratio_thresh)
		return -EINVAL;

	for (i = 0; i < pdev->cluster_num; i++) {
		for (j = 0; j < MONITOR_MAX; j++) {
			if (pdev->cpu_mpam_ref[i].bw_portion[j] > mbwu_max) {
				mbwu_max = pdev->cpu_mpam_ref[i].bw_portion[j];
				idx = j;
			}
		}
	}

	if (mbwu_max < pdev->l2_mbwu)
		return -EINVAL;

	for (i = 0; i < pdev->cluster_num; i++)
		l2_tp_sum += pdev->cpu_mpam_ref[i].l2_tp[idx];

	if (l2_tp_sum < pdev->l2_tp_per_cache)
		return -EINVAL;

	trace_cache_alloc_monitor_id_update(idx, l2_tp_sum, mbwu_max,
			pdev->l2_tp_per_cache, pdev->l2_mbwu);

	return idx;
}

static int cpu_mpam_init_group_config(struct cache_allocation *pdev,
			struct cpu_mpam_part_config *mpam_group_value,
			bool btt, bool thread_mpam_triggered)
{
	int i = 0;
	u32 apps_gear, gpu_gear, slc_id, dspri;
	struct mpam_config_val *mpam_val;

	if (!mpam_group_value || !mpam_group_value->mpam_val) {
		pr_err("cpu mpam init group has invalid input\n");
		return -ENOMEM;
	}

	mpam_val = mpam_group_value->mpam_val;

	if (thread_mpam_triggered && btt) {
		apps_gear = GEAR_LVL_MAX - 1;
		gpu_gear = GEAR_BYPASS;
		slc_id = 0x0;
		dspri = 2;
	} else {
		apps_gear = pdev->client_input[APPS];
		gpu_gear = pdev->client_input[GPU];
		slc_id = (thread_mpam_triggered ? 0x3 : 0x1);
		dspri = 0;
	}

	mpam_group_value->apps_p0_gears = apps_gear;
	mpam_group_value->gpu_gears = gpu_gear;

	for (i = 0; i < pdev->cluster_num; i++) {
		mpam_val[i].slc_partition_id = slc_id;
		mpam_val[i].dspri = dspri;
	}

	return 0;
}

static int cpu_mpam_compare_group_config(struct cache_allocation *pdev,
			struct cpu_mpam_part_config *mpam_group_value, bool btt,
			int idx, bool thread_mpam_triggered)
{
	int i;
	struct mpam_config_val *mpam_val_prev;
	struct mpam_config_val *mapm_val_cur;

	if (!pdev || !mpam_group_value || !mpam_group_value->mpam_val) {
		pr_err("invalid input\n");
		return -EINVAL;
	}

	if (idx < 0) {
		pr_err("invalid idx\n");
		return -EINVAL;
	}

	mapm_val_cur = mpam_group_value->mpam_val;
	mpam_val_prev = cpu_mpam_value[idx].mpam_val;
	if (!mpam_val_prev) {
		pr_err("previous mpam_val NULL\n");
		return -EINVAL;
	}

	if (thread_mpam_triggered && btt) {
		cpu_mpam_value[idx].apps_p0_gears = mpam_group_value->apps_p0_gears;
		cpu_mpam_value[idx].gpu_gears = mpam_group_value->gpu_gears;
	} else {
		cpu_mpam_value[idx].apps_p0_gears = pdev->client_input[APPS];
		cpu_mpam_value[idx].gpu_gears = pdev->client_input[GPU];
	}

	for (i = 0; i < pdev->cluster_num; i++) {
		if (mapm_val_cur[i].slc_partition_id !=
						mpam_val_prev[i].slc_partition_id)
			cpu_mpam_value[idx].mpam_val[i].slc_partition_id =
						mapm_val_cur->slc_partition_id;
	}

	return 0;
}

static int cpu_mpam_update_config(struct cache_allocation *pdev, int tt_idx)
{
	int part_id = -1;
	int i, j, ret;
	bool btt;
	struct cpu_mpam_part_config mpam_group_value;

	if (tt_idx < 0)
		return -EINVAL;

	part_id = cpu_mpam_find_part_by_monitor_id(tt_idx);

	if (part_id > 0)
		pdev->thread_mpam_triggered = true;
	else
		pdev->thread_mpam_triggered = false;

	mpam_group_value.mpam_val =
		kmalloc_array(pdev->cluster_num, sizeof(struct mpam_config_val), GFP_KERNEL);
	if (!mpam_group_value.mpam_val)
		return -ENOMEM;

	for (i = 0; i < MONITOR_MAX; i++) {
		struct mpam_set_cache_partition mpam_param;

		if (!cpu_mpam_value[i].monitor_en)
			continue;

		btt = (i == tt_idx);
		ret = cpu_mpam_init_group_config(pdev, &mpam_group_value,
					btt, pdev->thread_mpam_triggered);
		if (ret)
			continue;

		ret = cpu_mpam_compare_group_config(pdev, &mpam_group_value,
							btt, i, pdev->thread_mpam_triggered);
		if (ret < 0)
			continue;

		for (j = 0; j < pdev->cluster_num; j++) {
			mpam_param.msc_id = j;
			mpam_param.part_id =
				cpu_mpam_value[i].part_id + PARTID_RESERVED;
			mpam_param.cache_capacity =
				cpu_mpam_value[i].mpam_val[j].capacity;
			mpam_param.cpbm_mask =
				cpu_mpam_value[i].mpam_val[j].cpbm;
			mpam_param.dspri =
				cpu_mpam_value[i].mpam_val[j].dspri;
			mpam_param.slc_partition_id =
				cpu_mpam_value[i].mpam_val[j].slc_partition_id;
			mpam_param.mpam_config_ctrl = SET_ALL_CPU_TUNABLE;

			ret = qcom_mpam_set_cache_partition(&mpam_param);
			if (ret)
				pr_err("set mpam failed: ret=%d, tt=%d, monitor_id=%d, msc_id=%d\n",
						ret, tt_idx, i, j);
		}
	}

	for (i = 0; i < MONITOR_MAX; i++) {
		if (cpu_mpam_value[i].monitor_en) {
			trace_cache_alloc_cpu_mpam_value(cpu_mpam_value[i].part_id,
				cpu_mpam_value[i].monitor_id, cpu_mpam_value[i].monitor_en,
				cpu_mpam_value[i].apps_p0_gears, cpu_mpam_value[i].gpu_gears,
				cpu_mpam_value[i].mpam_val->slc_partition_id);
		}
	}

	trace_cache_alloc_cpu_mpam_monitor(pdev->thread_mpam_triggered, tt_idx);

	return tt_idx;
}

static void slc_get_monitor_data(struct cache_allocation *pdev)
{
	union mon_values monitor_data;
	int i;

	monitor_data.ref.slc_mon_function = CACHE_MON_STATS_READ;

	for (i = 0; i < CLIENT_MAX; i++) {
		memcpy(pdev->slc_mon_value[i].prev, pdev->slc_mon_value[i].curr,
					sizeof(struct slc_mon_stats));

		msc_system_mon_stats_read(SLC, &msc_queries[i], &monitor_data);
		pdev->slc_mon_value[i].curr->last_capture_time =
					monitor_data.mon_stats.last_capture_time;
		if (i != CAMERA)
			pdev->slc_mon_value[i].curr->num_cache_lines =
					monitor_data.mon_stats.num_cache_lines;

		pdev->slc_mon_value[i].curr->slc_fe_bytes =
					monitor_data.mon_stats.slc_fe_bytes;
		pdev->slc_mon_value[i].curr->slc_be_bytes =
					monitor_data.mon_stats.slc_be_bytes;
	}
}

static void slc_parse_monitor_data(struct cache_allocation *pdev)
{
	int i;
	u64 time_delta;

	for (i = 0; i < CLIENT_MAX; i++) {
		time_delta = (pdev->slc_mon_value[i].curr->last_capture_time -
					pdev->slc_mon_value[i].prev->last_capture_time) * 100;
		client_ref[i].cap_kb = pdev->slc_mon_value[i].curr->num_cache_lines / 16;
		client_ref[i].fe_mbps = (pdev->slc_mon_value[i].curr->slc_fe_bytes -
					pdev->slc_mon_value[i].prev->slc_fe_bytes) *
							K_F / time_delta;
		client_ref[i].be_mbps = (pdev->slc_mon_value[i].curr->slc_be_bytes -
					pdev->slc_mon_value[i].prev->slc_be_bytes) *
							K_F / time_delta;
	}
}

static void platform_slc_monitor(struct cache_allocation *pdev)
{
	pdev->win_count++;
	if (pdev->win_count_config != pdev->win_count) {
		pdev->win_active = false;
		return;
	}

	int i;

	slc_get_monitor_data(pdev);

	if (pdev->enable_thread_mpam)
		cpu_mpam_get_monitor_data(pdev);

	slc_parse_monitor_data(pdev);

	if (pdev->enable_thread_mpam)
		cpu_mpam_parse_monitor_data(pdev);

	for (i = 0; i < CLIENT_MAX; i++)
		trace_cache_alloc_cap_fe_be(client[i], client_ref[i].cap_kb,
						client_ref[i].fe_mbps, client_ref[i].be_mbps);

	if (pdev->enable_thread_mpam) {
		int j;

		for (i = 0; i < pdev->cluster_num; i++) {
			for (j = 0; j < MONITOR_MAX; j++) {
				if (pdev->cpu_mpam_ref[i].mon_enable_map[j])
					trace_cache_alloc_cpu_mpam_mon_ref(i, j,
						pdev->cpu_mpam_ref[i].csu_mon_cnt[j],
						pdev->cpu_mpam_ref[i].mbw_mon_bw[j],
						pdev->cpu_mpam_ref[i].bw_portion[j],
						pdev->cpu_mpam_ref[i].l2_tp[j]);
			}
		}
	}

	pdev->win_count = 0;
	pdev->win_active = true;
}

static bool client_input_aggregation(struct cache_allocation *pdev,
					int *gear_lvl, uint64_t sum_fe)
{
	int i;
	int new_input[CLIENT_MAX] = {0};
	bool config_changed = false;

	for (i = 0; i < CLIENT_MAX; i++)
		new_input[i] = gear_lvl[i];

	if (pdev->enable_thread_mpam) {
		int tt_index;
		int apps_gear, gpu_gear;

		pdev->cpu_mpam_bw_ratio = client_ref[APPS].fe_mbps * 100 / sum_fe;
		tt_index = cpu_mpam_get_tt_index(pdev);

		if (cpu_mpam_update_config(pdev, tt_index) >= 0) {
			apps_gear = cpu_mpam_value[tt_index].apps_p0_gears;
			gpu_gear  = cpu_mpam_value[tt_index].gpu_gears;

			if (apps_gear != pdev->thread_mpam_input[APPS] ||
				gpu_gear != pdev->thread_mpam_input[GPU]) {
				pdev->thread_mpam_input[APPS] = apps_gear;
				pdev->thread_mpam_input[GPU]  = gpu_gear;
			}

			new_input[APPS] = pdev->thread_mpam_input[APPS];
			new_input[GPU]  = pdev->thread_mpam_input[GPU];
		}
	}

	for (i = 0; i < CLIENT_MAX; i++) {
		if (new_input[i] != pdev->client_input[i]) {
			pdev->fe_be_weight_status[i] = 1;
			config_changed = true;
		} else
			pdev->fe_be_weight_status[i] = 0;
		pdev->client_input[i] = new_input[i];
	}

	return config_changed;
}

static void fe_be_weight_gov(struct cache_allocation *pdev)
{
	uint64_t client_bw_wgt[CLIENT_MAX] = {0};
	uint64_t client_cur_wgt[CLIENT_MAX] = {0};
	uint64_t client_cal_size_kb[CLIENT_MAX] = {0};
	int gear_lvl[CLIENT_MAX] = {0};
	uint64_t sum_fe = 0, sum_be = 0, sum_bw = 0, client_total_bw = 0;
	int i, ret;

	platform_slc_monitor(pdev);
	if (!pdev->win_active)
		return;

	for (i = 0; i < CAMERA; i++) {
		sum_fe += client_ref[i].fe_mbps;
		sum_be += client_ref[i].be_mbps;
	}
	sum_bw = sum_fe + sum_be;

	for (i = 0; i < CLIENT_MAX; i++) {
		client_total_bw = client_ref[i].fe_mbps + client_ref[i].be_mbps;
		if (i == CAMERA) {
			client_bw_wgt[i] = client_total_bw * 1000 / (sum_bw + client_total_bw);
			client_cal_size_kb[i] = client_bw_wgt[i] * pdev->slc_size_kb / 1000;
			if (client_cal_size_kb[i] > lookup_table[GEAR_LVL_12][1])
				client_cal_size_kb[i] = lookup_table[GEAR_LVL_12][1];
		} else {
			client_bw_wgt[i] = client_total_bw * 1000 / sum_bw;
			client_cur_wgt[i] = client_ref[i].cap_kb * 1000 / pdev->slc_size_kb;
			client_cal_size_kb[i] = (pdev->wt_prop * client_bw_wgt[i] +
						(100 - pdev->wt_prop) * client_cur_wgt[i]) *
						pdev->slc_size_kb / (100 * 1000);
		}

		gear_lvl[i] = lookup_ceil(client_cal_size_kb[i]);
		if (gear_lvl[i] < 0) {
			pr_err("fail to lookup gear level for client %d.\n", i);
			return;
		}

		trace_cache_alloc_fe_be_update(client[i], client_bw_wgt[i], client_cur_wgt[i],
					client_cal_size_kb[i], pdev->wt_prop, gear_lvl[i]);
	}

	if (client_input_aggregation(pdev, gear_lvl, sum_fe)) {
		ret = cache_allocation_configure(pdev, CLIENT_MAX);
		if (ret < 0)
			WARN_ON(1);
	}
}

static void cache_allocation_gov_select(struct cache_allocation *pdev)
{
	mutex_lock(&pdev->lock);
	switch (pdev->current_governor) {
	case 0:
		freq_mon_gov(pdev);
		break;
	case 1:
		bw_mon_ratio_gov(pdev);
		break;
	case 2:
		fe_be_weight_gov(pdev);
		break;
	}
	mutex_unlock(&pdev->lock);
}

static ssize_t available_governors_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	int i, cnt = 0;

	for (i = 0; i < ARRAY_SIZE(gov_list); i++) {
		if (i != ARRAY_SIZE(gov_list) - 1)
			cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%s ", gov_list[i]);
		else
			cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%s\n", gov_list[i]);
	}

	return cnt;
}
static DEVICE_ATTR_RO(available_governors);

static ssize_t current_governor_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int i;
	int cnt = 0;

	for (i = 0; i < ARRAY_SIZE(gov_list); i++) {
		if (i == pd->current_governor)
			cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%s\n", gov_list[i]);
	}

	return cnt;
}

static ssize_t current_governor_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int ret, i;
	char gov_name[GOV_NAME_LEN + 1] = {};

	ret = sscanf(buf, "%s", gov_name);
	if (ret != 1)
		return -EINVAL;
	mutex_lock(&pd->lock);
	for (i = 0; i < ARRAY_SIZE(gov_list); i++) {
		if (!strcmp(gov_name, gov_list[i]))
			pd->current_governor = i;
	}
	mutex_unlock(&pd->lock);
	return count;
}
static DEVICE_ATTR_RW(current_governor);

static ssize_t win_count_config_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->win_count_config);
}

QCOM_CACHE_ALLOCATION_ATTR_STORE(win_count_config);
static DEVICE_ATTR_RW(win_count_config);

static ssize_t wt_proportion_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->wt_prop);
}

static ssize_t wt_proportion_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (val < 0 || val > 100) {
		pr_err("input error\n");
		return -EINVAL;
	}

	mutex_lock(&pd->lock);
	pd->wt_prop =  val;
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(wt_proportion);

static ssize_t tp_proportion_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->l2_tp_per_cache);
}

static ssize_t tp_proportion_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (val < 0) {
		pr_err("input error\n");
		return -EINVAL;
	}

	mutex_lock(&pd->lock);
	pd->l2_tp_per_cache =  val;
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(tp_proportion);

static ssize_t mbwu_proportion_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->l2_mbwu);
}

static ssize_t mbwu_proportion_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (val < 0 || val > 100) {
		pr_err("input error\n");
		return -EINVAL;
	}

	mutex_lock(&pd->lock);
	pd->l2_mbwu =  val;
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(mbwu_proportion);

static ssize_t cpu_mpam_bw_ratio_thresh_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->cpu_mpam_bw_ratio_thresh);
}

static ssize_t cpu_mpam_bw_ratio_thresh_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (val < 0 || val > 100) {
		pr_err("input error\n");
		return -EINVAL;
	}

	mutex_lock(&pd->lock);
	pd->cpu_mpam_bw_ratio_thresh = val;
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(cpu_mpam_bw_ratio_thresh);

static ssize_t bw_mon_ratio_thresh_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int i, cnt = 0;

	for (i = 0; i < pd->config->bw_ratio_cfg->bw_mon_ratio_thresh_size; i++)
		cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d ",
					pd->config->bw_ratio_cfg->bw_mon_ratio_thresh[i]);
	cnt += scnprintf(buf + cnt, SZ_4K - cnt, "\n");

	return cnt;
}

static ssize_t bw_mon_ratio_thresh_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int var[4] = {0};
	int ret, i = 0;
	char *kbuf, *s, *str;

	kbuf = kstrdup(buf, GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	s = kbuf;
	while (((str = strsep(&s, " ")) != NULL) && i <
			pd->config->bw_ratio_cfg->bw_mon_ratio_thresh_size) {
		ret = kstrtoint(str, 10, &var[i]);
		if (ret < 0) {
			pr_err("Invalid value :%d\n", ret);
			goto out;
		}
		i++;
	}

	mutex_lock(&pd->lock);
	for (i = 0; i < pd->config->bw_ratio_cfg->bw_mon_ratio_thresh_size; i++)
		pd->config->bw_ratio_cfg->bw_mon_ratio_thresh[i] = var[i];
	mutex_unlock(&pd->lock);

out:
	kfree(kbuf);
	return count;
}
static DEVICE_ATTR_RW(bw_mon_ratio_thresh);

static ssize_t freq_mon_thresh_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int i, cnt = 0;

	for (i = 0; i < pd->cluster_num; i++) {
		cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d ",
					pd->config->freq_cfg[i].cpu_boost_thresh);
		cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d ",
					pd->config->freq_cfg[i].cpu_restore_thresh);
	}

	cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d\n",
				pd->config->freq_cfg[0].gpu_instant_thresh);

	for (i = 0; i < pd->cluster_num; i++) {
		cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d ",
					pd->config->freq_cfg[i].cpu_instant_thresh[0]);
		cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d ",
					pd->config->freq_cfg[i].cpu_instant_thresh[1]);
	}

	cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d\n",
				pd->config->freq_cfg[1].gpu_instant_thresh);

	return cnt;
}

static ssize_t freq_mon_thresh_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	int var[10] = {0};
	int ret, i = 0;
	char *kbuf, *s, *str;

	kbuf = kstrdup(buf, GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	s = kbuf;
	while (((str = strsep(&s, " ")) != NULL) && i < 10) {
		ret = kstrtoint(str, 10, &var[i]);
		if (ret < 0) {
			pr_err("Invalid value :%d\n", ret);
			goto out;
		}
		i++;
	}

	mutex_lock(&pd->lock);
	for (i = 0; i < pd->cluster_num; i++) {
		pd->config->freq_cfg[i].cpu_boost_thresh = var[i * 2];
		pd->config->freq_cfg[i].cpu_restore_thresh = var[i * 2 + 1];
		pd->config->freq_cfg[i].cpu_instant_thresh[0] = var[i * 2 + 5];
		pd->config->freq_cfg[i].cpu_instant_thresh[1] = var[i * 2 + 6];
		pd->config->freq_cfg[i].gpu_instant_thresh = var[i * 5 + 4];
	}
	mutex_unlock(&pd->lock);

out:
	kfree(kbuf);
	return count;
}
static DEVICE_ATTR_RW(freq_mon_thresh);

static ssize_t cpu_mpam_status_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	int i, j, cnt = 0;
	struct cache_allocation *pd = dev_get_drvdata(dev);

	if (!pd->enable_thread_mpam) {
		cnt += scnprintf(buf + cnt, SZ_4K,
			"enable_thread_mpam: %d\n", pd->enable_thread_mpam);
		return cnt;
	}

	for (i = 0; i < MONITOR_MAX; i++) {
		if (cpu_mpam_value[i].monitor_en) {
			cnt += scnprintf(buf + cnt, SZ_4K - cnt, "%d %d %d %d %d\n",
				cpu_mpam_value[i].part_id, cpu_mpam_value[i].monitor_id,
				cpu_mpam_value[i].monitor_en, cpu_mpam_value[i].apps_p0_gears,
				cpu_mpam_value[i].gpu_gears);
			for (j = 0; j < pd->cluster_num; j++) {
				cnt += scnprintf(buf + cnt, SZ_4K - cnt,
					"%d: cmax=%d, cpbm=0x%x, prio=%d, slc_partid=%d\n", j,
					cpu_mpam_value[i].mpam_val[j].capacity,
					cpu_mpam_value[i].mpam_val[j].cpbm,
					cpu_mpam_value[i].mpam_val[j].dspri,
					cpu_mpam_value[i].mpam_val[j].slc_partition_id);
			}
		}
	}

	return cnt;
}
static DEVICE_ATTR_RO(cpu_mpam_status);

static ssize_t enable_thread_mpam_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->enable_thread_mpam);
}

static ssize_t enable_thread_mpam_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	bool val;

	if (kstrtobool(buf, &val))
		return -EINVAL;

	mutex_lock(&pd->lock);

	if (pd->enable_thread_mpam == val) {
		mutex_unlock(&pd->lock);
		return count;
	}

	pd->enable_thread_mpam = val;
	mutex_unlock(&pd->lock);

	return count;
}
static DEVICE_ATTR_RW(enable_thread_mpam);

static ssize_t enable_monitor_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->enable_monitor);
}

static ssize_t enable_monitor_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);
	bool val;
	int ret = 0;

	if (kstrtobool(buf, &val))
		return -EINVAL;

	mutex_lock(&pd->lock);

	if (pd->enable_monitor == val) {
		mutex_unlock(&pd->lock);
		return count;
	}

	pd->enable_monitor = val;
	pd->running_flag = val;
	mutex_unlock(&pd->lock);

	if (pd->enable_monitor) {
		save_gear_for_client(pd);
		schedule_delayed_work(&pd->work, msecs_to_jiffies(pd->sampling_time_ms));
	} else {
		mutex_lock(&pd->lock);
		pd->freq_mon_status = 0;
		pd->bw_mon_ratio_gov_flag = false;
		pd->bw_mon_ratio_status = 0;
		pd->fe_be_weight_gov_flag = false;
		restore_gear_for_client(pd);
		ret = cache_allocation_configure(pd, CLIENT_NUM_2);
		mutex_unlock(&pd->lock);
		if (ret < 0)
			WARN_ON(1);

		cancel_delayed_work_sync(&pd->work);
	}

	return count;
}
static DEVICE_ATTR_RW(enable_monitor);

static ssize_t sampling_time_ms_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	struct cache_allocation *pd = dev_get_drvdata(dev);

	return scnprintf(buf, SZ_4K, "%d\n", pd->sampling_time_ms);
}

QCOM_CACHE_ALLOCATION_ATTR_STORE(sampling_time_ms);
static DEVICE_ATTR_RW(sampling_time_ms);

static struct attribute *cache_allocation_sysfs_attrs[] = {
	&dev_attr_enable_monitor.attr,
	&dev_attr_sampling_time_ms.attr,
	&dev_attr_freq_mon_thresh.attr,
	&dev_attr_win_count_config.attr,
	&dev_attr_wt_proportion.attr,
	&dev_attr_tp_proportion.attr,
	&dev_attr_mbwu_proportion.attr,
	&dev_attr_cpu_mpam_bw_ratio_thresh.attr,
	&dev_attr_bw_mon_ratio_thresh.attr,
	&dev_attr_current_governor.attr,
	&dev_attr_available_governors.attr,
	&dev_attr_enable_thread_mpam.attr,
	&dev_attr_cpu_mpam_status.attr,
	NULL,
};

static struct attribute_group cache_allocation_attribute_group = {
	.attrs = cache_allocation_sysfs_attrs,
};

static void cache_allocation_monitor_work(struct work_struct *work)
{
	struct cache_allocation *pdev = container_of(work, struct cache_allocation,
						work.work);

	cpu_gpu_freq_update(pdev);
	cache_allocation_gov_select(pdev);
	trace_cache_alloc_config_check(pdev->current_governor,
						pdev->client_input, CLIENT_MAX);

	mutex_lock(&pdev->lock);
	pdev->running_flag = true;
	mutex_unlock(&pdev->lock);

	schedule_delayed_work(&pdev->work, msecs_to_jiffies(pdev->sampling_time_ms));
}

static int cache_allocation_alloc_buffers(struct platform_device *pdev,
					struct cache_allocation *pd)
{
	pd->config = devm_kcalloc(&pdev->dev, pd->cluster_num,
					sizeof(*pd->config), GFP_KERNEL);
	if (!pd->config)
		return -ENOMEM;

	pd->config->freq_cfg = devm_kcalloc(&pdev->dev, pd->cluster_num,
					sizeof(struct freq_mon_config), GFP_KERNEL);
	if (!pd->config->freq_cfg)
		return -ENOMEM;

	pd->config->bw_ratio_cfg = devm_kzalloc(&pdev->dev,
					sizeof(struct bw_ratio_config), GFP_KERNEL);
	if (!pd->config->bw_ratio_cfg)
		return -ENOMEM;

	pd->cpu_freq_prev = devm_kcalloc(&pdev->dev, pd->cluster_num,
					sizeof(u32), GFP_KERNEL);
	if (!pd->cpu_freq_prev)
		return -ENOMEM;

	pd->cpu_freq_curr = devm_kcalloc(&pdev->dev, pd->cluster_num,
					sizeof(u32), GFP_KERNEL);
	if (!pd->cpu_freq_curr)
		return -ENOMEM;

	pd->client_input = devm_kcalloc(&pdev->dev, ARRAY_SIZE(msc_queries),
					sizeof(*pd->client_input), GFP_KERNEL);
	if (!pd->client_input)
		return -ENOMEM;

	pd->client_input_ext = devm_kcalloc(&pdev->dev, ARRAY_SIZE(msc_queries),
					sizeof(*pd->client_input_ext), GFP_KERNEL);
	if (!pd->client_input_ext)
		return -ENOMEM;

	pd->thread_mpam_input = devm_kcalloc(&pdev->dev, 2,
					sizeof(*pd->thread_mpam_input), GFP_KERNEL);
	if (!pd->thread_mpam_input)
		return -ENOMEM;

	return 0;
}

static int cache_allocation_alloc_mon_buffers(struct platform_device *pdev,
					struct cache_allocation *pd)
{
	int i, j;

	pd->bw_monitor_data = devm_kcalloc(&pdev->dev, ARRAY_SIZE(slc_config),
					sizeof(*pd->bw_monitor_data), GFP_KERNEL);
	if (!pd->bw_monitor_data)
		return -ENOMEM;

	pd->slc_mon_value = devm_kcalloc(&pdev->dev, ARRAY_SIZE(msc_queries),
					sizeof(*pd->slc_mon_value), GFP_KERNEL);
	if (!pd->slc_mon_value)
		return -ENOMEM;

	for (i = 0; i < ARRAY_SIZE(msc_queries); i++) {
		pd->slc_mon_value[i].prev = devm_kcalloc(&pdev->dev, 1,
					sizeof(struct slc_mon_stats), GFP_KERNEL);
		pd->slc_mon_value[i].curr = devm_kcalloc(&pdev->dev, 1,
					sizeof(struct slc_mon_stats), GFP_KERNEL);
	}

	pd->cpu_mon_value = devm_kcalloc(&pdev->dev, pd->cluster_num,
					sizeof(*pd->cpu_mon_value), GFP_KERNEL);
	if (!pd->cpu_mon_value)
		return -ENOMEM;

	for (i = 0; i < pd->cluster_num; i++) {
		pd->cpu_mon_value[i].cpu_mon_prev = devm_kcalloc(&pdev->dev, 1,
					sizeof(struct monitors_value), GFP_KERNEL);
		pd->cpu_mon_value[i].cpu_mon_curr = devm_kcalloc(&pdev->dev, 1,
					sizeof(struct monitors_value), GFP_KERNEL);
	}

	pd->cpu_mpam_ref = devm_kcalloc(&pdev->dev, pd->cluster_num,
					sizeof(struct cpu_mpam_mon_ref), GFP_KERNEL);
	if (!pd->cpu_mpam_ref)
		return -ENOMEM;

	for (i = 0; i < MONITOR_MAX; i++) {
		cpu_mpam_value[i].mpam_val = devm_kcalloc(&pdev->dev, pd->cluster_num,
						sizeof(struct mpam_config_val), GFP_KERNEL);
		if (!cpu_mpam_value[i].mpam_val)
			return -ENOMEM;

		for (j = 0; j < pd->cluster_num; j++) {
			cpu_mpam_value[i].mpam_val[j].capacity = 100;
			cpu_mpam_value[i].mpam_val[j].dspri = 0;
		}
	}

	return 0;
}

static int cache_allocation_init_hw(struct platform_device *pdev,
				struct cache_allocation *pd)
{
	struct resource *res;
	int ret;

	ret = qcom_mpam_get_version(&mpam_version);
	if (ret || mpam_version.version < 0x10000) {
		dev_err(&pdev->dev, "Platform MPAM is not available\n");
		return -ENODEV;
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "mon-base");
	if (!res) {
		dev_err(&pdev->dev, "Error getting mon-base resource\n");
		return -ENODEV;
	}

	pd->mon_base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (IS_ERR_OR_NULL(pd->mon_base)) {
		dev_err(&pdev->dev, "Error ioremap mpam_mon_base\n");
		return -ENODEV;
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "cpu-mon-base");
	if (!res) {
		dev_err(&pdev->dev, "Error getting cpu-mon-base resource\n");
		return -ENODEV;
	}

	pd->cpu_mon_base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (IS_ERR_OR_NULL(pd->cpu_mon_base)) {
		dev_err(&pdev->dev, "Error ioremap cpu mon base\n");
		return -ENODEV;
	}

	return 0;
}

static int cache_allocation_probe(struct platform_device *pdev)
{
	struct cache_allocation *pd;
	struct soc_config *config;
	int ret = 0;

	config = (struct soc_config *)of_device_get_match_data(&pdev->dev);
	if (!config)
		return -ENODEV;

	pd = devm_kzalloc(&pdev->dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	ret = of_property_read_u32(pdev->dev.of_node, "qcom,cluster-num",
				&pd->cluster_num);
	if (ret)
		return -EINVAL;

	ret = of_property_read_u32(pdev->dev.of_node, "qcom,slc-size-kb",
				&pd->slc_size_kb);
	if (ret)
		return -EINVAL;

	ret = cache_allocation_alloc_buffers(pdev, pd);
	if (ret)
		return ret;

	ret = cache_allocation_alloc_mon_buffers(pdev, pd);
	if (ret)
		return ret;

#if IS_ENABLED(CONFIG_QTI_GPU_RESOURCE_ENABLED)
	struct platform_device *gpu_pdev;
	struct device_link *link;

	pd->gpu_np = of_parse_phandle(pdev->dev.of_node, "qcom,devfreq", 0);
	if (IS_ERR(pd->gpu_np))
		return PTR_ERR(pd->gpu_np);

	gpu_pdev = of_find_device_by_node(pd->gpu_np);
	if (!gpu_pdev) {
		pr_err("Cannot find device node %s\n",
			pd->gpu_np->name);
		of_node_put(pd->gpu_np);
		return -ENODEV;
	}

	link = device_link_add(&pdev->dev, &gpu_pdev->dev,
		DL_FLAG_AUTOPROBE_CONSUMER);

	put_device(&gpu_pdev->dev);

	if (!link) {
		pr_err("add gpu device_link fail\n");
		return -ENODEV;
	}

	if (link->status == DL_STATE_DORMANT) {
		pr_warn("kgsl not probed yet\n");
		device_link_del(link);
		return -EPROBE_DEFER;
	}

	device_link_del(link);
	pd->df = devfreq_get_devfreq_by_node(pd->gpu_np);
	if (IS_ERR(pd->df)) {
		of_node_put(pd->gpu_np);
		return PTR_ERR(pd->df);
	}

	of_node_put(pd->gpu_np);
#endif

	ret = cache_allocation_init_hw(pdev, pd);
	if (ret)
		return ret;

	memcpy(pd->config->freq_cfg, config->freq_cfg,
				pd->cluster_num * sizeof(struct freq_mon_config));
	memcpy(pd->config->bw_ratio_cfg, config->bw_ratio_cfg, sizeof(struct bw_ratio_config));
	pd->dev = &pdev->dev;
	pd->enable_monitor = false;
	pd->running_flag = false;
	pd->sampling_time_ms = SAMPLING_MS;

	pd->wt_prop = DEFAULT_WEIGHT_PROPORTION;
	pd->current_governor = 2;
	pd->freq_mon_status = 0;
	pd->bw_mon_ratio_status = 0;
	pd->win_count_config = 1;
	pd->win_active = false;
	pd->client_input[APPS] = 0;
	pd->client_input[GPU] = 0;
	pd->client_input[NSP] = 0;
	pd->l2_tp_per_cache = config->cpu_mpam_cfg->tp;
	pd->l2_mbwu = config->cpu_mpam_cfg->mbwu;
	pd->cpu_mpam_bw_ratio_thresh = config->cpu_mpam_cfg->bw_ratio;

	ret = devm_device_add_group(pd->dev, &cache_allocation_attribute_group);
	if (ret < 0) {
		dev_err(pd->dev, "couldn't register sysfs group\n");
		return ret;
	}

	mutex_init(&pd->lock);
	INIT_DEFERRABLE_WORK(&pd->work, cache_allocation_monitor_work);
	platform_set_drvdata(pdev, pd);

	return 0;
}

static void cache_allocation_remove(struct platform_device *pdev)
{
	struct cache_allocation *pd = platform_get_drvdata(pdev);

	cancel_delayed_work_sync(&pd->work);
}

static struct freq_mon_config canoe_cpu_gpu_freq_cfg[] = {
	[0] = {
		.cluster_id = 0,
		.cpu_boost_thresh = 1500000,
		.cpu_restore_thresh = 1000000,
		.cpu_instant_thresh = { 115200, 1996800 },
		.gpu_instant_thresh = 443,
	},
	[1] = {
		.cluster_id = 6,
		.cpu_boost_thresh = 1500000,
		.cpu_restore_thresh = 1400000,
		.cpu_instant_thresh = { 1689600, 3072000 },
		.gpu_instant_thresh = 607,
	},
};

static struct freq_mon_config alor_cpu_gpu_freq_cfg[] = {
	[0] = {
		.cluster_id = 0,
		.cpu_boost_thresh = 1500000,
		.cpu_restore_thresh = 1000000,
		.cpu_instant_thresh = { 115200, 1996800 },
		.gpu_instant_thresh = 443,
	},
	[1] = {
		.cluster_id = 6,
		.cpu_boost_thresh = 1500000,
		.cpu_restore_thresh = 1400000,
		.cpu_instant_thresh = { 1689600, 3072000 },
		.gpu_instant_thresh = 607,
	},
};

static struct freq_mon_config art_cpu_gpu_freq_cfg[] = {
	[0] = {
		.cluster_id = 0,
		.cpu_boost_thresh = 1500000,
		.cpu_restore_thresh = 1000000,
		.cpu_instant_thresh = { 115200, 1996800 },
		.gpu_instant_thresh = 443,
	},
};

static struct freq_mon_config pebble_cpu_gpu_freq_cfg[] = {
	[0] = {
		.cluster_id = 0,
		.cpu_boost_thresh = 1500000,
		.cpu_restore_thresh = 1000000,
		.cpu_instant_thresh = { 115200, 1996800 },
		.gpu_instant_thresh = 443,
	},
};

static int canoe_bw_mon_ratio_thresh[] = { 10, 50, 150, 1000};
static struct client_ratio_gear canoe_bw_gear[] = {
		{GEAR_BYPASS, GEAR_LVL_11},
		{GEAR_LVL_5, GEAR_LVL_11},
		{GEAR_LVL_10, GEAR_LVL_11},
		{GEAR_LVL_10, GEAR_LVL_6},
		{GEAR_LVL_10, GEAR_BYPASS},
};

static struct bw_ratio_config canoe_bw_ratio_cfg = {
	.bw_mon_ratio_thresh = canoe_bw_mon_ratio_thresh,
	.bw_mon_ratio_thresh_size = ARRAY_SIZE(canoe_bw_mon_ratio_thresh),
	.bw_gear = canoe_bw_gear,
	.bw_gear_size = ARRAY_SIZE(canoe_bw_gear),
};

static struct cpu_mpam_config canoe_cpu_mpam_cfg = {
	.tp = 600,
	.mbwu = 30,
	.bw_ratio = 55,
};

static int alor_bw_mon_ratio_thresh[] = { 10, 50, 150, 1000};
static struct client_ratio_gear alor_bw_gear[] = {
		{GEAR_BYPASS, GEAR_LVL_9},
		{GEAR_LVL_4, GEAR_LVL_9},
		{GEAR_LVL_9, GEAR_LVL_9},
		{GEAR_LVL_9,  GEAR_LVL_4},
		{GEAR_LVL_9, GEAR_BYPASS},
};

static struct bw_ratio_config alor_bw_ratio_cfg = {
	.bw_mon_ratio_thresh = alor_bw_mon_ratio_thresh,
	.bw_mon_ratio_thresh_size = ARRAY_SIZE(alor_bw_mon_ratio_thresh),
	.bw_gear = alor_bw_gear,
	.bw_gear_size = ARRAY_SIZE(alor_bw_gear),
};

static struct cpu_mpam_config alor_cpu_mpam_cfg = {
	.tp = 600,
	.mbwu = 30,
	.bw_ratio = 55,
};

static int art_bw_mon_ratio_thresh[] = { 10, 50, 150, 1000};
static struct client_ratio_gear art_bw_gear[] = {
		{GEAR_BYPASS, GEAR_LVL_11},
		{GEAR_LVL_5, GEAR_LVL_11},
		{GEAR_LVL_10, GEAR_LVL_11},
		{GEAR_LVL_10, GEAR_LVL_6},
		{GEAR_LVL_10, GEAR_BYPASS},
};

static struct bw_ratio_config art_bw_ratio_cfg = {
	.bw_mon_ratio_thresh = art_bw_mon_ratio_thresh,
	.bw_mon_ratio_thresh_size = ARRAY_SIZE(art_bw_mon_ratio_thresh),
	.bw_gear = art_bw_gear,
	.bw_gear_size = ARRAY_SIZE(art_bw_gear),
};

static struct cpu_mpam_config art_cpu_mpam_cfg = {
	.tp = 600,
	.mbwu = 40,
	.bw_ratio = 55,
};

static int pebble_bw_mon_ratio_thresh[] = { 10, 50, 150, 1000};
static struct client_ratio_gear pebble_bw_gear[] = {
		{GEAR_BYPASS, GEAR_LVL_11},
		{GEAR_LVL_5, GEAR_LVL_11},
		{GEAR_LVL_10, GEAR_LVL_11},
		{GEAR_LVL_10, GEAR_LVL_6},
		{GEAR_LVL_10, GEAR_BYPASS},
};

static struct bw_ratio_config pebble_bw_ratio_cfg = {
	.bw_mon_ratio_thresh = pebble_bw_mon_ratio_thresh,
	.bw_mon_ratio_thresh_size = ARRAY_SIZE(pebble_bw_mon_ratio_thresh),
	.bw_gear = pebble_bw_gear,
	.bw_gear_size = ARRAY_SIZE(pebble_bw_gear),
};

static struct cpu_mpam_config pebble_cpu_mpam_cfg = {
	.tp = 600,
	.mbwu = 40,
	.bw_ratio = 55,
};

struct soc_config canoe_config = {
	.freq_cfg = canoe_cpu_gpu_freq_cfg,
	.bw_ratio_cfg = &canoe_bw_ratio_cfg,
	.cpu_mpam_cfg = &canoe_cpu_mpam_cfg,
};

struct soc_config alor_config = {
	.freq_cfg = alor_cpu_gpu_freq_cfg,
	.bw_ratio_cfg = &alor_bw_ratio_cfg,
	.cpu_mpam_cfg = &alor_cpu_mpam_cfg,
};

struct soc_config art_config = {
	.freq_cfg = art_cpu_gpu_freq_cfg,
	.bw_ratio_cfg = &art_bw_ratio_cfg,
	.cpu_mpam_cfg = &art_cpu_mpam_cfg,
};

struct soc_config pebble_config = {
	.freq_cfg = pebble_cpu_gpu_freq_cfg,
	.bw_ratio_cfg = &pebble_bw_ratio_cfg,
	.cpu_mpam_cfg = &pebble_cpu_mpam_cfg,
};

static const struct of_device_id cache_allocation_table[] = {
	{ .compatible = "qcom,cache-allocation-canoe", .data = &canoe_config },
	{ .compatible = "qcom,cache-allocation-alor", .data = &alor_config },
	{ .compatible = "qcom,cache-allocation-art", .data = &art_config },
	{ .compatible = "qcom,cache-allocation-pebble", .data = &pebble_config },
	{ },
};
MODULE_DEVICE_TABLE(of, cache_allocation_table);

static struct platform_driver cache_allocation_driver = {
	.probe = cache_allocation_probe,
	.remove = cache_allocation_remove,
	.driver = {
		.name = "cache allocation",
		.of_match_table = cache_allocation_table,
	},
};
module_platform_driver(cache_allocation_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Qualcomm Technologies, Inc. (QTI) cache allocation driver");
