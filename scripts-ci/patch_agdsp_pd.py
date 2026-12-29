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
old = '''	pr_info("%s,of_genpd_add_provider_simple ret = %d\\n", __func__, ret);

	return 0;
'''
new = '''	pr_info("%s,of_genpd_add_provider_simple ret = %d\\n", __func__, ret);

	/*
	 * Stock DT has no power-domains on the audio consumers, so nobody
	 * would ever power AGCP: do it once here and keep it on.
	 */
	ret = sprd_agdsp_pw_on(&dsp_ac->pd);
	pr_info("x669: agdsp always-on power_on ret = %d\\n", ret);

	return 0;
'''
assert s.count(old) == 1
s = s.replace(old, new)
old = "\t\tmbox_chan_txdone(g_agdsp_mboxchan, 0);\n"
assert s.count(old) == 1
s = s.replace(old, "\t\tif (g_agdsp_mboxchan)\n\t\t\tmbox_chan_txdone(g_agdsp_mboxchan, 0);\n")
open(p, "w").write(s)
print("agdsp_pd: match unisoc,agdsp-access + permanent power-on")
