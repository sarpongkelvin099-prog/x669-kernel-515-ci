import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/audio/sprd_audio/agdsp_pd/agdsp_pd.c"
s = open(p).read()

old = '''	{ .compatible = "sprd,agdsp-pd" },
'''
new = '''	{ .compatible = "sprd,agdsp-pd" },
	{ .compatible = "unisoc,agdsp-access" },
'''
assert s.count(old) == 1
s = s.replace(old, new)

# stock DT has no power-domains on the audio consumers: attach them by name
helper = '''static const char * const x669_pd_users[] = {
	"56750000.audio-codec",
	"64200000.spi:pmic@0:audio-codec@1000",
	"56401000.pdm-dmic",
	"56480000.vbc",
	"sprd-fe-dai",
	"sprd-compr-audio",
	"sprd-pcm-audio",
	"audiocp-dvfs",
};

static int x669_pd_attach_one(struct device *dev, void *data)
{
	int i, r;

	for (i = 0; i < ARRAY_SIZE(x669_pd_users); i++) {
		if (strcmp(dev_name(dev), x669_pd_users[i]))
			continue;
		r = pm_genpd_add_device((struct generic_pm_domain *)data, dev);
		pr_info("x669: genpd attach %s ret=%d\\n", dev_name(dev), r);
	}
	return 0;
}

static int agdsp_access_initialize('''
old = "static int agdsp_access_initialize("
assert s.count(old) == 1
s = s.replace(old, helper)

old = '''	pr_info("%s,of_genpd_add_provider_simple ret = %d\\n", __func__, ret);

	return 0;
'''
new = '''	pr_info("%s,of_genpd_add_provider_simple ret = %d\\n", __func__, ret);

	bus_for_each_dev(&platform_bus_type, NULL, &dsp_ac->pd,
			 x669_pd_attach_one);

	return 0;
'''
assert s.count(old) == 1
s = s.replace(old, new)

old = "\\t\\tmbox_chan_txdone(g_agdsp_mboxchan, 0);\\n".replace("\\t","\t").replace("\\n","\n")
assert s.count(old) == 1
s = s.replace(old, "\t\tif (g_agdsp_mboxchan)\n\t\t\tmbox_chan_txdone(g_agdsp_mboxchan, 0);\n")
open(p, "w").write(s)
print("agdsp_pd: stock node match + attach consumers to genpd by name")
