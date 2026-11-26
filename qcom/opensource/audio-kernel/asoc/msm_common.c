// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2020-2021, The Linux Foundation. All rights reserved.
 * Copyright (c) 2022-2023 Qualcomm Innovation Center, Inc. All rights reserved.
 */

#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/of_device.h>
#include <linux/arch_topology.h>
#include <linux/cpu.h>
#include <sound/control.h>
#include <sound/core.h>
#include <sound/soc.h>
#include <sound/pcm_params.h>
#include <asoc/msm-cdc-pinctrl.h>
#include <dsp/spf-core.h>
#include <dsp/msm_audio_ion.h>
#include <sound/info.h>
#include <dsp/audio_prm.h>
#include <dsp/digital-cdc-rsc-mgr.h>

#include "msm_common.h"

#ifndef topology_cluster_id
#define topology_cluster_id(cpu) topology_physical_package_id(cpu)
#endif

struct snd_card_pdata {
	struct kobject snd_card_kobj;
	int card_status;
};

static struct snd_card_pdata *snd_card_pdata;
static DEFINE_MUTEX(snd_card_sysfs_lock);

#define to_asoc_mach_common_pdata(kobj) \
	container_of((kobj), struct msm_common_pdata, aud_dev_kobj)

#define DEVICE_ENABLE 1
#define DEVICE_DISABLE 0

#define ARRAY_SZ 21
#define BUF_SZ 32
#define DIR_SZ 10

#define MAX_CODEC_DAI 8
//NEED CHK #define TDM_SLOT_WIDTH_BITS 32
#define TDM_SLOT_WIDTH_BITS 32
#define TDM_MAX_SLOTS 4
#define MI2S_NUM_CHANNELS 2

#define SAMPLING_RATE_44P1KHZ   44100
#define SAMPLING_RATE_88P2KHZ   88200
#define SAMPLING_RATE_176P4KHZ  176400
#define SAMPLING_RATE_352P8KHZ  352800

static struct attribute device_state_attr = {
	.name = "state",
	.mode = 0660,
};

static struct attribute card_state_attr = {
	.name = "card_state",
	.mode = 0660,
};

#define MAX_PORT 20
#define CODEC_CHMAP "Channel Map"

enum backend_id {
	SLIM = 1,
	CODEC_DMA,
};

struct chmap_pdata {
	int id;
	uint32_t num_codec_dai;
	struct snd_soc_dai *dai[MAX_CODEC_DAI];
};

#define MAX_USR_INPUT 10
#define MSM_LL_QOS_VALUE	300 /* time in us to ensure LPM doesn't go in C3/C4 */

static ssize_t aud_dev_sysfs_store(struct kobject *kobj,
		struct attribute *attr,
		const char *buf, size_t count)
{
	struct msm_common_pdata *pdata = to_asoc_mach_common_pdata(kobj);
	char input[MAX_USR_INPUT + 1], *cursor = input, *token;
	int values[2];
	unsigned int n = 0;
	ssize_t ret;

	(void)attr;
	if (!count || count > MAX_USR_INPUT || memchr(buf, '\0', count))
		return -EINVAL;
	memcpy(input, buf, count);
	input[count] = '\0';
	while ((token = strsep(&cursor, " \t\n"))) {
		if (!*token)
			continue;
		if (n == ARRAY_SIZE(values) || kstrtoint(token, 10, &values[n]))
			return -EINVAL;
		n++;
	}
	if (n != ARRAY_SIZE(values) || values[0] < 0 ||
	    (unsigned int)values[0] >= pdata->num_aud_devs ||
	    values[1] < DEVICE_DISABLE || values[1] > DEVICE_ENABLE)
		return -EINVAL;

	mutex_lock(&pdata->state_lock);
	if (!pdata->state_live) {
		ret = -ENODEV;
	} else {
		pdata->aud_dev_state[values[0]] = values[1];
		if (values[1] == DEVICE_ENABLE)
			pdata->dsp_sessions_closed = 0;
		ret = count;
	}
	mutex_unlock(&pdata->state_lock);
	return ret;
}

static const struct sysfs_ops aud_dev_sysfs_ops = {
	.store = aud_dev_sysfs_store,
};

static void aud_dev_release(struct kobject *kobj);

static const struct kobj_type aud_dev_ktype = {
	.sysfs_ops = &aud_dev_sysfs_ops,
	.release = aud_dev_release,
};

static void aud_dev_release(struct kobject *kobj)
{
	struct msm_common_pdata *pdata = to_asoc_mach_common_pdata(kobj);
	int i;

	for (i = 0; i < MI2S_TDM_AUXPCM_MAX; i++)
		of_node_put(pdata->mi2s_gpio_p[i]);
	for (i = 0; i < MI2S_TDM_AUXPCM_MAX; i++)
		mutex_destroy(&pdata->lock[i]);
	mutex_destroy(&pdata->state_lock);
	mutex_destroy(&pdata->qos_lock);
	mutex_destroy(&pdata->hw_vote_lock);
	kfree(pdata->aud_dev_state);
	kfree(pdata);
}

static int aud_dev_sysfs_init(struct msm_common_pdata *pdata)
{
	int ret = 0;
	char dir[10] = "aud_dev";

	ret = kobject_add(&pdata->aud_dev_kobj, kernel_kobj, "%s", dir);
	if (ret < 0) {
		pr_err("%s: Failed to add kobject %s, err = %d\n",
		       __func__, dir, ret);
		return ret;
	}

	ret = sysfs_create_file(&pdata->aud_dev_kobj, &device_state_attr);
	if (ret < 0) {
		pr_err("%s: Failed to add wdsp_boot sysfs entry to %s\n",
			__func__, dir);
		goto fail_create_file;
	}

	return ret;

fail_create_file:
	kobject_del(&pdata->aud_dev_kobj);
	return ret;
}

int snd_card_notify_user(snd_card_status_t card_status)
{
	int ret = 0;

	if (card_status != SND_CARD_STATUS_OFFLINE && card_status != SND_CARD_STATUS_ONLINE)
		return -EINVAL;
	mutex_lock(&snd_card_sysfs_lock);
	if (!snd_card_pdata) {
		ret = -ENODEV;
	} else {
		WRITE_ONCE(snd_card_pdata->card_status, card_status);
		sysfs_notify(&snd_card_pdata->snd_card_kobj, NULL, "card_state");
	}
	mutex_unlock(&snd_card_sysfs_lock);
	return ret;
}

int snd_card_set_card_status(snd_card_status_t card_status)
{
	int ret = 0;

	if (card_status != SND_CARD_STATUS_OFFLINE && card_status != SND_CARD_STATUS_ONLINE)
		return -EINVAL;
	mutex_lock(&snd_card_sysfs_lock);
	if (!snd_card_pdata)
		ret = -ENODEV;
	else
		WRITE_ONCE(snd_card_pdata->card_status, card_status);
	mutex_unlock(&snd_card_sysfs_lock);
	return ret;
}

static ssize_t snd_card_sysfs_show(struct kobject *kobj,
		struct attribute *attr, char *buf)
{
	struct snd_card_pdata *pdata = container_of(kobj, struct snd_card_pdata, snd_card_kobj);

	(void)attr;
	return snprintf(buf, BUF_SZ, "%d", READ_ONCE(pdata->card_status));
}

static ssize_t snd_card_sysfs_store(struct kobject *kobj,
		struct attribute *attr, const char *buf, size_t count)
{
	struct snd_card_pdata *pdata = container_of(kobj, struct snd_card_pdata, snd_card_kobj);
	int status;

	(void)attr;
	if (!count || count > MAX_USR_INPUT || memchr(buf, '\0', count) ||
	    kstrtoint(buf, 10, &status) ||
	    (status != SND_CARD_STATUS_OFFLINE && status != SND_CARD_STATUS_ONLINE))
		return -EINVAL;
	WRITE_ONCE(pdata->card_status, status);
	sysfs_notify(kobj, NULL, "card_state");
	return count;
}

static const struct sysfs_ops snd_card_sysfs_ops = {
	.show = snd_card_sysfs_show,
	.store = snd_card_sysfs_store,
};

static void snd_card_sysfs_release(struct kobject *kobj)
{
	kfree(container_of(kobj, struct snd_card_pdata, snd_card_kobj));
}

static const struct kobj_type snd_card_ktype = {
	.sysfs_ops = &snd_card_sysfs_ops,
	.release = snd_card_sysfs_release,
};

int snd_card_sysfs_init(void)
{
	int ret = 0;
	char dir[DIR_SZ] = "snd_card";
	struct snd_card_pdata *pdata;

	mutex_lock(&snd_card_sysfs_lock);
	if (snd_card_pdata)
		goto done;
	pdata = kcalloc(1, sizeof(*pdata), GFP_KERNEL);
	if (!pdata) {
		ret = -ENOMEM;
		goto done;
	}
	ret = kobject_init_and_add(&pdata->snd_card_kobj, &snd_card_ktype,
		kernel_kobj, dir);
	if (ret < 0) {
		pr_err("%s: Failed to add kobject %s, err = %d\n",
			__func__, dir, ret);
		goto put_kobject;
	}

	ret = sysfs_create_file(&pdata->snd_card_kobj, &card_state_attr);
	if (ret < 0) {
		pr_err("%s: Failed to add snd_card sysfs entry to %s\n",
			__func__, dir);
		kobject_del(&pdata->snd_card_kobj);
		goto put_kobject;
	}

	snd_card_pdata = pdata;
	goto done;
put_kobject:
	kobject_put(&pdata->snd_card_kobj);
done:
	mutex_unlock(&snd_card_sysfs_lock);
	return ret;
}

void snd_card_sysfs_deinit(void)
{
	struct snd_card_pdata *pdata;

	mutex_lock(&snd_card_sysfs_lock);
	pdata = snd_card_pdata;
	snd_card_pdata = NULL;
	if (pdata) {
		sysfs_remove_file(&pdata->snd_card_kobj, &card_state_attr);
		kobject_del(&pdata->snd_card_kobj);
		kobject_put(&pdata->snd_card_kobj);
	}
	mutex_unlock(&snd_card_sysfs_lock);
}

static void check_userspace_service_state(struct snd_soc_pcm_runtime *rtd,
						struct msm_common_pdata *pdata)
{
	if (rtd->num >= pdata->num_aud_devs)
		return;
	mutex_lock(&pdata->state_lock);
	if (!pdata->state_live)
		goto done;
	dev_info(rtd->card->dev,"%s: pcm_id %d state %d\n", __func__,
				rtd->num, pdata->aud_dev_state[rtd->num]);

	if (pdata->aud_dev_state[rtd->num] == DEVICE_ENABLE) {
		dev_info(rtd->card->dev, "%s userspace service crashed\n",
					__func__);
		if (pdata->dsp_sessions_closed == 0) {
			/*Issue close all graph cmd to DSP*/
			spf_core_apm_close_all();
			/*unmap all dma mapped buffers*/
			msm_audio_ion_crash_handler();
			pdata->dsp_sessions_closed = 1;
		}
		/*Reset the state as sysfs node wont be triggred*/
		pdata->aud_dev_state[rtd->num] = 0;
	}
done:
	mutex_unlock(&pdata->state_lock);
}

static int get_mi2s_tdm_auxpcm_intf_index(const char *stream_name)
{

	if (!strnstr(stream_name, "TDM", strlen(stream_name)) &&
	    !strnstr(stream_name, "MI2S", strlen(stream_name)) &&
	    !strnstr(stream_name, "AUXPCM", strlen(stream_name)))
		return -EINVAL;

	if (strnstr(stream_name, "LPAIF_RXTX", strlen(stream_name)))
		return QUAT_MI2S_TDM_AUXPCM;
	else if (strnstr(stream_name, "LPAIF_WSA", strlen(stream_name)))
		return SEN_MI2S_TDM_AUXPCM;
	else if (strnstr(stream_name, "LPAIF_VA", strlen(stream_name)))
		return QUIN_MI2S_TDM_AUXPCM;
	else if (strnstr(stream_name, "LPAIF_AUD", strlen(stream_name)))
		return SEC_MI2S_TDM_AUXPCM;
	else if (strnstr(stream_name, "LPAIF", strlen(stream_name))) {
		if (strnstr(stream_name, "PRIMARY", strlen(stream_name)))
			return PRI_MI2S_TDM_AUXPCM;
		else if (strnstr(stream_name, "TERTIARY", strlen(stream_name)))
			return TER_MI2S_TDM_AUXPCM;
	}
	pr_debug("%s: stream name %s does not match\n", __func__, stream_name);
	return -EINVAL;
}

static bool is_fractional_sample_rate(unsigned int sample_rate)
{
	switch (sample_rate) {
	case SAMPLING_RATE_44P1KHZ:
	case SAMPLING_RATE_88P2KHZ:
	case SAMPLING_RATE_176P4KHZ:
	case SAMPLING_RATE_352P8KHZ:
		return true;
	default:
		return false;
	}
	return false;
}

static int get_mi2s_clk_id(int index)
{
	int clk_id = -EINVAL;

	switch(index) {
	case PRI_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_PRI_MI2S_IBIT;
		break;
	case SEC_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_SEP_MI2S_IBIT;
		break;
	case TER_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_TER_MI2S_IBIT;
		break;
	case QUAT_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_QUAD_MI2S_IBIT;
		break;
	case QUIN_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_QUI_MI2S_IBIT;
		break;
	case SEN_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_SEN_MI2S_IBIT;
		break;
	default:
		pr_err("%s: Invalid interface index: %d\n", __func__, index);
	}
	pr_debug("%s: clk id: %d\n", __func__, clk_id);
	return clk_id;
}

static int get_tdm_clk_id(int index)
{
	int clk_id = -EINVAL;

	switch(index) {
	case PRI_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_PRI_TDM_IBIT;
		break;
	case SEC_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_SEP_TDM_IBIT;
		break;
	case TER_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_TER_TDM_IBIT;
		break;
	case QUAT_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_QUAD_TDM_IBIT;
		break;
	case QUIN_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_QUI_TDM_IBIT;
		break;
	case SEN_MI2S_TDM_AUXPCM:
		clk_id = CLOCK_ID_SEN_TDM_IBIT;
		break;
	default:
		pr_err("%s: Invalid interface index: %d\n", __func__, index);
	}
	pr_debug("%s: clk id: %d\n", __func__, clk_id);
	return clk_id;
}

int mi2s_tdm_hw_vote_req(struct msm_common_pdata *pdata, int enable)
{
	int ret = 0;

	if (!pdata || (pdata->lpass_audio_hw_vote == NULL)) {
		pr_err("%s: pdata or lpass audio hw vote node NULL", __func__);
		return -EINVAL;
	}

	pr_debug("%s: lpass audio hw vote for fractional sample rate enable: %d\n",
				__func__, enable);

	mutex_lock(&pdata->hw_vote_lock);
	if (enable) {
		if (atomic_read(&pdata->lpass_audio_hw_vote_ref_cnt) == 0) {
			ret = digital_cdc_rsc_mgr_hw_vote_enable(pdata->lpass_audio_hw_vote, NULL);
			if (ret < 0) {
				pr_err("%s lpass audio hw vote enable failed %d\n",
					__func__, ret);
				goto done;
			}
		}
		atomic_inc(&pdata->lpass_audio_hw_vote_ref_cnt);
	} else {
		if (atomic_read(&pdata->lpass_audio_hw_vote_ref_cnt) > 0 &&
		    atomic_dec_and_test(&pdata->lpass_audio_hw_vote_ref_cnt))
			digital_cdc_rsc_mgr_hw_vote_disable(pdata->lpass_audio_hw_vote, NULL);
	}
done:
	mutex_unlock(&pdata->hw_vote_lock);
	return ret;
}

int msm_common_snd_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params)
{
	int ret = 0;
	int slot_width = TDM_SLOT_WIDTH_BITS;
	int slots;
	int sample_width;
	unsigned int rate;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	const char *stream_name = rtd->dai_link->stream_name;
	struct snd_soc_card *card = rtd->card;
	struct msm_common_pdata *pdata = msm_common_get_pdata(card);
	int index = get_mi2s_tdm_auxpcm_intf_index(stream_name);
	struct clk_cfg intf_clk_cfg;

	dev_dbg(rtd->card->dev,
		"%s: substream = %s  stream = %d\n",
		__func__, substream->name, substream->stream);

	if (!pdata) {
		dev_err(rtd->card->dev, "%s: pdata is NULL\n", __func__);
		return -EINVAL;
	}

	if (index >= 0) {
		mutex_lock(&pdata->lock[index]);
		if (atomic_read(&pdata->lpass_intf_clk_ref_cnt[index]) == 0) {
			if ((strnstr(stream_name, "TDM", strlen(stream_name)))) {
				slots = pdata->tdm_max_slots;
				rate = params_rate(params);

				ret = get_tdm_clk_id(index);
				if ( ret < 0)
					goto done;

				intf_clk_cfg.clk_id = ret;
				intf_clk_cfg.clk_freq_in_hz = rate * slot_width * slots;
				intf_clk_cfg.clk_attri =
					CLOCK_ATTRIBUTE_INVERT_COUPLE_NO;
				intf_clk_cfg.clk_root = 0;

				if (pdata->is_audio_hw_vote_required[index]  &&
					is_fractional_sample_rate(rate)) {
					ret = mi2s_tdm_hw_vote_req(pdata, 1);
					if (ret < 0) {
						pr_err("%s lpass audio hw vote enable failed %d\n",
							__func__, ret);
						goto done;
					}
					pdata->hw_vote_active[index] = true;
				}
				pr_debug("%s: clk_id :%d clk freq %d\n", __func__,
					intf_clk_cfg.clk_id, intf_clk_cfg.clk_freq_in_hz);
				ret = audio_prm_set_lpass_clk_cfg(&intf_clk_cfg, 1);
				if (ret < 0) {
					pr_err("%s: prm lpass tdm clk cfg set failed ret %d\n",
						__func__, ret);
					if (pdata->hw_vote_active[index]) {
						mi2s_tdm_hw_vote_req(pdata, 0);
						pdata->hw_vote_active[index] = false;
					}
					goto done;
				}
			} else if ((strnstr(stream_name, "MI2S", strlen(stream_name)))) {

				ret =  get_mi2s_clk_id(index);
				if (ret < 0)
					goto done;

				intf_clk_cfg.clk_id =  ret;
				rate = params_rate(params);
				switch (params_format(params)) {
				case SNDRV_PCM_FORMAT_S24_LE:
				case SNDRV_PCM_FORMAT_S24_3LE:
				case SNDRV_PCM_FORMAT_S32_LE:
					sample_width = 32;
					break;
				case SNDRV_PCM_FORMAT_S16_LE:
				default:
					sample_width = 16;
					pr_debug("%s: bitwidth set to default : %d\n",
							__func__, sample_width);
				}

				intf_clk_cfg.clk_freq_in_hz = rate *
					MI2S_NUM_CHANNELS * sample_width;
				intf_clk_cfg.clk_attri = pdata->mi2s_clk_attribute[index];
				intf_clk_cfg.clk_root = CLOCK_ROOT_DEFAULT;

				if (pdata->is_audio_hw_vote_required[index]  &&
					is_fractional_sample_rate(rate)) {
					ret = mi2s_tdm_hw_vote_req(pdata, 1);
					if (ret < 0) {
						pr_err("%s lpass audio hw vote enable failed %d\n",
						__func__, ret);
						goto done;
					}
					pdata->hw_vote_active[index] = true;
				}
				pr_debug("%s: mi2s clk_id :%d clk freq %d\n", __func__,
					intf_clk_cfg.clk_id, intf_clk_cfg.clk_freq_in_hz);
				ret = audio_prm_set_lpass_clk_cfg(&intf_clk_cfg, 1);
				if (ret < 0) {
					pr_err("%s: prm lpass mi2s clk cfg set failed ret %d\n",
						__func__, ret);
					if (pdata->hw_vote_active[index]) {
						mi2s_tdm_hw_vote_req(pdata, 0);
						pdata->hw_vote_active[index] = false;
					}
					goto done;
				}
			} else {
				pr_err("%s: unsupported stream name: %s\n",
					__func__, stream_name);
				goto done;
			}
		}
		atomic_inc(&pdata->lpass_intf_clk_ref_cnt[index]);
done:
		mutex_unlock(&pdata->lock[index]);
	}
	return ret;
}

int msm_common_snd_startup(struct snd_pcm_substream *substream)
{
	int ret = 0;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_card *card = rtd->card;
	struct msm_common_pdata *pdata = msm_common_get_pdata(card);
	const char *stream_name = rtd->dai_link->stream_name;
	int index = get_mi2s_tdm_auxpcm_intf_index(stream_name);

	dev_dbg(rtd->card->dev,
		"%s: substream = %s  stream = %d\n",
		__func__, substream->name, substream->stream);

	if (!pdata) {
		dev_err(rtd->card->dev, "%s: pdata is NULL\n", __func__);
		return -EINVAL;
	}

	if (index >= 0) {
		mutex_lock(&pdata->lock[index]);
		if (pdata->mi2s_gpio_p[index]) {
			if (atomic_read(&(pdata->mi2s_gpio_ref_cnt[index])) == 0) {
				ret = msm_cdc_pinctrl_select_active_state(
						pdata->mi2s_gpio_p[index]);
				if (ret) {
				  pr_err("%s:pinctrl set actve fail with %d\n",
							__func__, ret);
					goto done;
				}
			}
			atomic_inc(&(pdata->mi2s_gpio_ref_cnt[index]));
		}
done:
		mutex_unlock(&pdata->lock[index]);
	}
	return ret;
}

void msm_common_snd_shutdown(struct snd_pcm_substream *substream)
{
	int ret;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_card *card = rtd->card;
	struct msm_common_pdata *pdata = msm_common_get_pdata(card);
	const char *stream_name = rtd->dai_link->stream_name;
	int index = get_mi2s_tdm_auxpcm_intf_index(stream_name);
	struct clk_cfg intf_clk_cfg;

	memset(&intf_clk_cfg, 0, sizeof(struct clk_cfg));
	pr_debug("%s(): substream = %s  stream = %d\n", __func__,
			substream->name, substream->stream);

	if (!pdata) {
		dev_err(card->dev, "%s: pdata is NULL\n", __func__);
		return;
	}

	check_userspace_service_state(rtd, pdata);

	if (index >= 0) {
		mutex_lock(&pdata->lock[index]);
		atomic_dec(&pdata->lpass_intf_clk_ref_cnt[index]);
		if (atomic_read(&pdata->lpass_intf_clk_ref_cnt[index]) == 0) {
			if ((strnstr(stream_name, "TDM", strlen(stream_name)))) {
				ret = get_tdm_clk_id(index);
				if (ret > 0) {
					intf_clk_cfg.clk_id = ret;
					ret = audio_prm_set_lpass_clk_cfg(&intf_clk_cfg, 0);
					if (ret < 0)
						pr_err("%s: prm tdm clk cfg set failed ret %d\n",
						__func__, ret);
				}
			} else if((strnstr(stream_name, "MI2S", strlen(stream_name)))) {
				ret = get_mi2s_clk_id(index);
				if (ret > 0) {
					intf_clk_cfg.clk_id = ret;
					ret = audio_prm_set_lpass_clk_cfg(&intf_clk_cfg, 0);
					if (ret < 0)
						pr_err("%s: prm mi2s clk cfg disable failed ret %d\n",
							__func__, ret);
				}
			} else {
				pr_err("%s: unsupported stream name: %s\n",
					__func__, stream_name);
			}

			if (pdata->hw_vote_active[index]) {
				ret = mi2s_tdm_hw_vote_req(pdata, 0);
				pdata->hw_vote_active[index] = false;
			}
		} else if (atomic_read(&pdata->lpass_intf_clk_ref_cnt[index]) < 0) {
			atomic_set(&pdata->lpass_intf_clk_ref_cnt[index], 0);
		}

		if (pdata->mi2s_gpio_p[index]) {
			atomic_dec(&pdata->mi2s_gpio_ref_cnt[index]);
			if (atomic_read(&pdata->mi2s_gpio_ref_cnt[index]) == 0)  {
				ret = msm_cdc_pinctrl_select_sleep_state(
					pdata->mi2s_gpio_p[index]);
				if (ret)
					dev_err(card->dev,
					"%s: pinctrl set actv fail %d\n",
					__func__, ret);
			} else if (atomic_read(&pdata->mi2s_gpio_ref_cnt[index]) < 0) {
				atomic_set(&pdata->mi2s_gpio_ref_cnt[index], 0);
			}
		}
		mutex_unlock(&pdata->lock[index]);
	}
}

static void msm_audio_remove_qos_request(struct msm_common_pdata *pdata)
{
	unsigned int i;
	int ret;

	mutex_lock(&pdata->qos_lock);
	for (i = 0; i < MSM_AUDIO_QOS_CORES; i++) {
		if (dev_pm_qos_request_active(&pdata->audio_qos_req[i])) {
			ret = dev_pm_qos_remove_request(&pdata->audio_qos_req[i]);
			if (ret < 0)
				pr_err("%s: remove latency request failed: %d\n", __func__, ret);
		}
		if (pdata->audio_qos_dev[i]) {
			put_device(pdata->audio_qos_dev[i]);
			pdata->audio_qos_dev[i] = NULL;
		}
	}
	pdata->num_qos_requests = 0;
	pdata->qos_client_active_cnt = 0;
	pdata->pm_qos_controls_registered = false;
	mutex_unlock(&pdata->qos_lock);
}

static int msm_audio_add_qos_request(struct msm_common_pdata *pdata)
{
	unsigned long min_capacity = ULONG_MAX;
	struct device *cpu_dev;
	unsigned int i;
	int cpu, ret;

	/* Capacity, not cluster numbering/order, identifies the Silver cores.
	 * Requests are dense and bounded even with sparse logical CPU IDs.
	 */
	for_each_cpu(cpu, cpu_possible_mask) {
		if (get_cpu_device(cpu))
			min_capacity = min(min_capacity, topology_get_cpu_scale(cpu));
	}
	if (min_capacity == ULONG_MAX)
		return -ENODEV;

	for_each_cpu(cpu, cpu_possible_mask) {
		cpu_dev = get_cpu_device(cpu);
		if (!cpu_dev || topology_get_cpu_scale(cpu) != min_capacity)
			continue;
		i = pdata->num_qos_requests;
		pdata->audio_qos_dev[i] = get_device(cpu_dev);
		ret = dev_pm_qos_add_request(cpu_dev, &pdata->audio_qos_req[i],
				DEV_PM_QOS_RESUME_LATENCY, PM_QOS_CPU_LATENCY_DEFAULT_VALUE);
		if (ret < 0) {
			pr_err("%s: add latency request for cpu %d failed: %d\n", __func__, cpu, ret);
			msm_audio_remove_qos_request(pdata);
			return ret;
		}
		if (++pdata->num_qos_requests == MSM_AUDIO_QOS_CORES)
			break;
	}
	return 0;
}

int msm_common_snd_init(struct platform_device *pdev, struct snd_soc_card *card)
{
	struct msm_common_pdata *common_pdata = NULL;
	int count, ret = 0;
	uint32_t val_array[MI2S_TDM_AUXPCM_MAX] = {0};
	struct clk *lpass_audio_hw_vote = NULL;

	if (!card->num_links || msm_common_get_pdata(card))
		return -EINVAL;
	common_pdata = kcalloc(1, sizeof(struct msm_common_pdata), GFP_KERNEL);
	if (!common_pdata)
		return -ENOMEM;

	for (count = 0; count < MI2S_TDM_AUXPCM_MAX; count++) {
		mutex_init(&common_pdata->lock[count]);
		atomic_set(&common_pdata->mi2s_gpio_ref_cnt[count], 0);
		atomic_set(&common_pdata->lpass_intf_clk_ref_cnt[count], 0);
	}
	mutex_init(&common_pdata->state_lock);
	mutex_init(&common_pdata->qos_lock);
	mutex_init(&common_pdata->hw_vote_lock);
	atomic_set(&common_pdata->lpass_audio_hw_vote_ref_cnt, 0);
	/* One owner reference from here, including all failed init paths. */
	kobject_init(&common_pdata->aud_dev_kobj, &aud_dev_ktype);

	ret = of_property_read_u32(pdev->dev.of_node, "qcom,tdm-max-slots",
				&common_pdata->tdm_max_slots);
	if (ret) {
		dev_info(&pdev->dev, "%s: No DT match for tdm max slots\n",
			__func__);
	}
	if ((common_pdata->tdm_max_slots <= 0) || (common_pdata->tdm_max_slots >
			TDM_MAX_SLOTS)) {
		common_pdata->tdm_max_slots = TDM_MAX_SLOTS;
		dev_info(&pdev->dev, "%s: Using default tdm max slot: %d\n",
			__func__, common_pdata->tdm_max_slots);
	}

	/* Register LPASS audio hw vote */
	lpass_audio_hw_vote = devm_clk_get_optional(&pdev->dev, "lpass_audio_hw_vote");
	if (IS_ERR(lpass_audio_hw_vote)) {
		ret = PTR_ERR(lpass_audio_hw_vote);
		dev_dbg(&pdev->dev, "%s: clk get %s failed %d\n",
			__func__, "lpass_audio_hw_vote", ret);
		goto put_pdata;
	}
	common_pdata->lpass_audio_hw_vote = lpass_audio_hw_vote;

	ret = of_property_read_u32_array(pdev->dev.of_node,
				"qcom,mi2s-tdm-is-hw-vote-needed",
				val_array, MI2S_TDM_AUXPCM_MAX);
	if (ret) {
		dev_dbg(&pdev->dev, "%s:no qcom,mi2s-tdm-is-hw-vote-needed in DT node\n",
			__func__);
	} else {
		for (count = 0; count < MI2S_TDM_AUXPCM_MAX; count++) {
			common_pdata->is_audio_hw_vote_required[count] =
					val_array[count];
		}
	}

	ret = of_property_read_u32_array(pdev->dev.of_node, "qcom,tdm-clk-attribute",
			val_array, MI2S_TDM_AUXPCM_MAX);
	if (ret) {
		dev_info(&pdev->dev,
			"%s: No DT match for tdm clk attribute, set to default\n", __func__);
		for (count = 0; count < MI2S_TDM_AUXPCM_MAX; count++) {
			common_pdata->tdm_clk_attribute[count] =
				CLOCK_ATTRIBUTE_COUPLE_NO;
		}
	} else {
		for (count = 0; count < MI2S_TDM_AUXPCM_MAX; count++) {
			common_pdata->tdm_clk_attribute[count] =
					val_array[count];
		}
	}

	ret = of_property_read_u32_array(pdev->dev.of_node, "qcom,mi2s-clk-attribute",
			val_array, MI2S_TDM_AUXPCM_MAX);
	if (ret) {
		dev_info(&pdev->dev,
			"%s: No DT match for mi2s clk attribute, set to default\n", __func__);
		for (count = 0; count < MI2S_TDM_AUXPCM_MAX; count++) {
			common_pdata->mi2s_clk_attribute[count] =
				CLOCK_ATTRIBUTE_COUPLE_NO;
		}
	} else {
		for (count = 0; count < MI2S_TDM_AUXPCM_MAX; count++) {
			common_pdata->mi2s_clk_attribute[count] =
				val_array[count];
		}
	}

	common_pdata->mi2s_gpio_p[PRI_MI2S_TDM_AUXPCM] = of_parse_phandle(pdev->dev.of_node,
			"qcom,pri-mi2s-gpios", 0);
	common_pdata->mi2s_gpio_p[SEC_MI2S_TDM_AUXPCM] = of_parse_phandle(pdev->dev.of_node,
			"qcom,sec-mi2s-gpios", 0);
	common_pdata->mi2s_gpio_p[TER_MI2S_TDM_AUXPCM] = of_parse_phandle(pdev->dev.of_node,
			"qcom,tert-mi2s-gpios", 0);
	common_pdata->mi2s_gpio_p[QUAT_MI2S_TDM_AUXPCM] = of_parse_phandle(pdev->dev.of_node,
			"qcom,quat-mi2s-gpios", 0);
	common_pdata->mi2s_gpio_p[QUIN_MI2S_TDM_AUXPCM] = of_parse_phandle(pdev->dev.of_node,
			"qcom,quin-mi2s-gpios", 0);
	common_pdata->mi2s_gpio_p[SEN_MI2S_TDM_AUXPCM] = of_parse_phandle(pdev->dev.of_node,
			"qcom,sen-mi2s-gpios", 0);
	common_pdata->aud_dev_state = kcalloc(card->num_links,
						sizeof(uint8_t), GFP_KERNEL);
	if (!common_pdata->aud_dev_state) {
		ret = -ENOMEM;
		goto put_pdata;
	}
	dev_info(&pdev->dev, "num_links %d \n", card->num_links);
	common_pdata->num_aud_devs = card->num_links;

	ret = msm_audio_add_qos_request(common_pdata);
	if (ret)
		goto put_pdata;
	common_pdata->state_live = true;
	ret = aud_dev_sysfs_init(common_pdata);
	if (ret)
		goto remove_qos;

	msm_common_set_pdata(card, common_pdata);
	return 0;
remove_qos:
	common_pdata->state_live = false;
	msm_audio_remove_qos_request(common_pdata);
put_pdata:
	kobject_put(&common_pdata->aud_dev_kobj);
	return ret;
};

void msm_common_snd_deinit(struct msm_common_pdata *common_pdata)
{
	if (!common_pdata)
		return;

	/* Card unregister has already drained PCM and mixer callbacks. */
	mutex_lock(&common_pdata->state_lock);
	if (common_pdata->deinitialized) {
		mutex_unlock(&common_pdata->state_lock);
		return;
	}
	common_pdata->deinitialized = true;
	common_pdata->state_live = false;
	mutex_unlock(&common_pdata->state_lock);
	/* Drain sysfs stores before the final release destroys locks/state. */
	sysfs_remove_file(&common_pdata->aud_dev_kobj, &device_state_attr);
	kobject_del(&common_pdata->aud_dev_kobj);
	msm_audio_remove_qos_request(common_pdata);
	/* No runtime callback remains. Balance a vote retained through an
	 * aborted stream/DSP shutdown without touching another card's vote.
	 */
	mutex_lock(&common_pdata->hw_vote_lock);
	if (atomic_read(&common_pdata->lpass_audio_hw_vote_ref_cnt) > 0) {
		digital_cdc_rsc_mgr_hw_vote_disable(common_pdata->lpass_audio_hw_vote, NULL);
		atomic_set(&common_pdata->lpass_audio_hw_vote_ref_cnt, 0);
	}
	mutex_unlock(&common_pdata->hw_vote_lock);
	kobject_put(&common_pdata->aud_dev_kobj);
}

int msm_channel_map_info(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_BYTES;
	uinfo->count = sizeof(uint32_t) * MAX_PORT;

	return 0;
}

int msm_channel_map_get(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	struct chmap_pdata *kctl_pdata = snd_kcontrol_chip(kcontrol);
	struct snd_soc_dai *codec_dai = NULL;
	int backend_id = 0;
	uint32_t rx_ch[MAX_PORT] = {0}, tx_ch[MAX_PORT] = {0};
	uint32_t rx_ch_cnt = 0, tx_ch_cnt = 0;
	uint32_t *chmap_data = NULL;
	int ret = 0, len = 0, i = 0;

	if (kctl_pdata == NULL) {
		pr_debug("%s: chmap_pdata is not initialized\n", __func__);
		return -EINVAL;
	}

	codec_dai = kctl_pdata->dai[0];
	backend_id = kctl_pdata->id;

	switch (backend_id) {
	case SLIM: {
		uint32_t *chmap;
		uint32_t ch_cnt;

		ret = snd_soc_dai_get_channel_map(codec_dai,
				&tx_ch_cnt, tx_ch, &rx_ch_cnt, rx_ch);
		if (ret || (tx_ch_cnt == 0 && rx_ch_cnt == 0)) {
			pr_debug("%s: got incorrect channel map for backend_id:%d\n",
				 __func__, backend_id);
			return ret;
		}

		if (rx_ch_cnt) {
			chmap = rx_ch;
			ch_cnt = rx_ch_cnt;
		} else {
			chmap = tx_ch;
			ch_cnt = tx_ch_cnt;
		}
		if (ch_cnt > 2) {
			pr_err("%s: Incorrect channel count: %d\n", __func__, ch_cnt);
			return -EINVAL;
		}
		len = sizeof(uint32_t) * (ch_cnt + 1);
		chmap_data = kzalloc(len, GFP_KERNEL);
		if (!chmap_data)
			return -ENOMEM;

		chmap_data[0] = ch_cnt;
		for (i = 0; i < ch_cnt; i++)
			chmap_data[i+1] = chmap[i];

		memcpy(ucontrol->value.bytes.data, chmap_data, len);
		break;
	}
	case CODEC_DMA: {
		uint32_t cur_rx_ch = 0, cur_tx_ch = 0;
		uint32_t cur_rx_ch_cnt = 0, cur_tx_ch_cnt = 0;

		for (i = 0; i < kctl_pdata->num_codec_dai; ++i) {
			codec_dai = kctl_pdata->dai[i];
			if(!codec_dai) {
				continue;
			}
			cur_rx_ch_cnt = 0;
			cur_tx_ch_cnt = 0;
			cur_tx_ch = 0;
			cur_rx_ch = 0;
			ret = snd_soc_dai_get_channel_map(codec_dai,
					&cur_tx_ch_cnt, &cur_tx_ch,
					&cur_rx_ch_cnt, &cur_rx_ch);

			/* DAIs that not supports get_channel_map should pass */
			if (ret && (ret != -ENOTSUPP)) {
				pr_err("%s: get channel map failed for backend_id:%d,"
					 " ret:%d\n",
					 __func__, backend_id, ret);
				return ret;
			}

			rx_ch_cnt += cur_rx_ch_cnt;
			tx_ch_cnt += cur_tx_ch_cnt;
			rx_ch[0] |= cur_rx_ch;
			tx_ch[0] |= cur_tx_ch;
		}

		/* reset return value from the loop above */
		ret = 0;
		if (rx_ch_cnt == 0 && tx_ch_cnt == 0) {
			pr_debug("%s: incorrect ch map for backend_id:%d, RX Channel Cnt:%d, TX Channel Cnt:%d\n",
				__func__, backend_id, rx_ch_cnt, tx_ch_cnt);
			return ret;
		}

		chmap_data = kzalloc(sizeof(uint32_t) * 2, GFP_KERNEL);
		if (!chmap_data)
			return -ENOMEM;

		if (rx_ch_cnt) {
			chmap_data[0] = rx_ch_cnt;
			chmap_data[1] = rx_ch[0];
		} else {
			chmap_data[0] = tx_ch_cnt;
			chmap_data[1] = tx_ch[0];
		}
		memcpy(ucontrol->value.bytes.data, chmap_data,
					sizeof(uint32_t) * 2);
		break;
	}
	default:
		pr_err("%s, Invalid backend %d\n", __func__, backend_id);
		ret = -EINVAL;
		break;
	}
	kfree(chmap_data);

	return ret;
}

void msm_common_get_backend_name(const char *stream_name, char **backend_name)
{
	char arg[ARRAY_SZ] = {0};
	char value[61] = {0};

	sscanf(stream_name, "%20[^-]-%60s", arg, value);
	*backend_name = kzalloc(ARRAY_SZ, GFP_KERNEL);
	if (!(*backend_name))
		return;

	strlcpy(*backend_name, arg, ARRAY_SZ);
}

static int msm_audio_update_qos_request(struct msm_common_pdata *pdata, u32 latency)
{
	unsigned int i;
	int ret;
	u32 old_latency = pdata->qos_client_active_cnt ? MSM_LL_QOS_VALUE :
		PM_QOS_CPU_LATENCY_DEFAULT_VALUE;

	for (i = 0; i < pdata->num_qos_requests; i++) {
		if (!dev_pm_qos_request_active(&pdata->audio_qos_req[i])) {
			ret = -ENODEV;
			goto rollback;
		}
		ret = dev_pm_qos_update_request(&pdata->audio_qos_req[i], latency);
		if (ret < 0)
			goto rollback;
	}
	return 0;
rollback:
	while (i) {
		i--;
		dev_pm_qos_update_request(&pdata->audio_qos_req[i], old_latency);
	}
	return ret;
}

static int msm_qos_ctl_put(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_value *ucontrol)
{
	struct msm_common_pdata *pdata = snd_kcontrol_chip(kcontrol);
	unsigned int enable = ucontrol->value.enumerated.item[0];
	int ret = 0;

	if (!pdata)
		return -ENODEV;
	if (enable > 1)
		return -EINVAL;
	mutex_lock(&pdata->qos_lock);
	if (!pdata->num_qos_requests) {
		ret = -ENODEV;
		goto done;
	}
	if (enable) {
		if (pdata->qos_client_active_cnt == UINT_MAX) {
			ret = -EOVERFLOW;
			goto done;
		}
		if (!pdata->qos_client_active_cnt)
			ret = msm_audio_update_qos_request(pdata, MSM_LL_QOS_VALUE);
		if (!ret)
			pdata->qos_client_active_cnt++;
	} else {
		if (pdata->qos_client_active_cnt == 1)
			ret = msm_audio_update_qos_request(pdata, PM_QOS_CPU_LATENCY_DEFAULT_VALUE);
		if (!ret && pdata->qos_client_active_cnt)
			pdata->qos_client_active_cnt--;
	}
done:
	mutex_unlock(&pdata->qos_lock);
	return ret;
}

static int msm_qos_ctl_get(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_value *ucontrol)
{
	struct msm_common_pdata *pdata = snd_kcontrol_chip(kcontrol);

	if (!pdata)
		return -ENODEV;
	mutex_lock(&pdata->qos_lock);
	ucontrol->value.enumerated.item[0] = !!pdata->qos_client_active_cnt;
	mutex_unlock(&pdata->qos_lock);
	return 0;
}

static const char *const qos_text[] = {"Disable", "Enable"};

static SOC_ENUM_SINGLE_EXT_DECL(qos_vote, qos_text);

static const struct snd_kcontrol_new card_pm_qos_controls[] = {
	SOC_ENUM_EXT("PM_QOS Vote", qos_vote,
			msm_qos_ctl_get, msm_qos_ctl_put),
};

static void msm_qos_ctl_free(struct snd_kcontrol *kcontrol)
{
	struct msm_common_pdata *pdata = snd_kcontrol_chip(kcontrol);

	if (!pdata)
		return;
	mutex_lock(&pdata->qos_lock);
	msm_audio_update_qos_request(pdata, PM_QOS_CPU_LATENCY_DEFAULT_VALUE);
	pdata->qos_client_active_cnt = 0;
	pdata->pm_qos_controls_registered = false;
	mutex_unlock(&pdata->qos_lock);
	kobject_put(&pdata->aud_dev_kobj);
}

static int register_pm_qos_latency_controls(struct snd_soc_pcm_runtime *rtd) {
	struct snd_soc_component *lpass_cdc_component = NULL;
	struct msm_common_pdata *pdata = msm_common_get_pdata(rtd->card);
	struct snd_kcontrol *kcontrol;
	int ret = 0;

	if (!pdata)
		return -ENODEV;
	lpass_cdc_component = snd_soc_rtdcom_lookup(rtd, "lpass-cdc");
	if (!lpass_cdc_component) {
		pr_err("%s: could not find component for lpass-cdc\n",
				__func__);
		return -ENOTSUPP;
	}

	if (pdata->pm_qos_controls_registered)
		return 0;
	kcontrol = snd_soc_cnew(card_pm_qos_controls, pdata, NULL,
			lpass_cdc_component->name_prefix);
	if (!kcontrol)
		return -ENOMEM;
	/* The enum's private_value remains intact. The control owns its state
	 * reference until snd_card_free, including failed/deferred core binds.
	 */
	kobject_get(&pdata->aud_dev_kobj);
	kcontrol->private_free = msm_qos_ctl_free;
	/* snd_ctl_add also calls private_free on failure. */
	ret = snd_ctl_add(rtd->card->snd_card, kcontrol);
	if (!ret)
		pdata->pm_qos_controls_registered = true;
	return ret;
}

static void msm_channel_map_free(struct snd_kcontrol *kcontrol)
{
	kfree(snd_kcontrol_chip(kcontrol));
}

int msm_common_dai_link_init(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_soc_dai *codec_dai = asoc_rtd_to_codec(rtd, 0);
	struct snd_soc_component *component = NULL;
	struct snd_soc_dai_link *dai_link = rtd->dai_link;

	int ret = 0;
	int index = 0;
	const char *mixer_ctl_name = CODEC_CHMAP;
	char *mixer_str = NULL;
	char *backend_name = NULL;
	uint32_t ctl_len = 0;
	struct chmap_pdata *pdata;
	struct snd_kcontrol *kctl;
	struct snd_kcontrol_new msm_common_channel_map[1] = {
		{
			.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
			.name = "?",
			.access = SNDRV_CTL_ELEM_ACCESS_READWRITE,
			.info = msm_channel_map_info,
			.get = msm_channel_map_get,
			.private_value = 0,
		}
	};

	if (!codec_dai) {
		pr_err("%s: failed to get codec dai", __func__);
		return -EINVAL;
	}
	component = codec_dai->component;

	msm_common_get_backend_name(dai_link->stream_name, &backend_name);
	if (!backend_name) {
		pr_err("%s: failed to get backend name", __func__);
		return -EINVAL;
	}

	if ((!strncmp(backend_name, "SLIM", strlen("SLIM"))) ||
		(!strncmp(backend_name, "CODEC_DMA", strlen("CODEC_DMA")))) {
		ctl_len = strlen(dai_link->stream_name) + 1 +
				strlen(mixer_ctl_name) + 1;
		mixer_str = kzalloc(ctl_len, GFP_KERNEL);
		if (!mixer_str) {
			ret = -ENOMEM;
			goto free_backend;
		}

		snprintf(mixer_str, ctl_len, "%s %s", dai_link->stream_name,
				mixer_ctl_name);
		msm_common_channel_map[0].name = mixer_str;
		msm_common_channel_map[0].private_value = 0;
		pr_debug("Registering new mixer ctl %s\n", mixer_str);
		pdata = kzalloc(sizeof(*pdata), GFP_KERNEL);
		if (!pdata) {
			ret = -ENOMEM;
			goto free_mixer_str;
		}
		pdata->dai[0] = codec_dai;
		pdata->num_codec_dai = 1;
		if (!strncmp(backend_name, "SLIM", strlen("SLIM"))) {
			pdata->id = SLIM;
		} else {
			pdata->id = CODEC_DMA;
			if (rtd->dai_link->num_codecs <= MAX_CODEC_DAI) {
				pdata->num_codec_dai = rtd->dai_link->num_codecs;
				for_each_rtd_codec_dais(rtd, index, codec_dai) {
					pdata->dai[index] = codec_dai;
				}
			}
		}
		kctl = snd_soc_cnew(msm_common_channel_map, pdata, NULL, component->name_prefix);
		if (!kctl) {
			kfree(pdata);
			ret = -ENOMEM;
			goto free_mixer_str;
		}
		kctl->private_free = msm_channel_map_free;
		ret = snd_ctl_add(rtd->card->snd_card, kctl);
		if (ret)
			goto free_mixer_str;
	}
	ret = register_pm_qos_latency_controls(rtd);
	/* Non-LPASS links leave this control for a later LPASS link. */
	if (ret == -ENOTSUPP)
		ret = 0;

free_mixer_str:
	if (mixer_str) {
		kfree(mixer_str);
		mixer_str = NULL;
	}

free_backend:
	if (backend_name) {
		kfree(backend_name);
		backend_name = NULL;
	}

	return ret;
}
